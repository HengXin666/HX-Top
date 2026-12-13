//! Parallel disk usage scan: stays on one filesystem, counts allocated blocks, counts a hardlinked file once

use std::cmp::Reverse;
use std::collections::{BinaryHeap, HashSet};
use std::ffi::{OsStr, OsString};
use std::os::unix::fs::MetadataExt;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicU64, AtomicUsize, Ordering};
use std::sync::{Arc, Condvar, Mutex};
use std::thread;
use std::time::Instant;

use serde::Serialize;

pub const NONE: u32 = u32::MAX;
/// Kernel and runtime trees, skipped when scanning /
const SKIP: [&str; 4] = ["/proc", "/sys", "/dev", "/run"];
const SHARDS: usize = 16;

/// Directory names the cleanup rules look at, recorded during the walk so no second walk is needed
pub const CANDIDATE_NAMES: [&str; 9] = [
    "target",
    "node_modules",
    ".next",
    ".docusaurus",
    "build",
    ".tmp-check",
    ".wt",
    ".hxoa-wt",
    "workers",
];

pub struct Node {
    pub name: Box<OsStr>,
    pub parent: u32,
    /// Files directly inside plus the directory's own blocks
    pub own: u64,
    pub total: u64,
    pub files: u64,
    pub all_files: u64,
    pub mtime: i64,
    pub first_child: u32,
    pub next_sibling: u32,
    pub unreadable: bool,
}

#[derive(Debug, Clone)]
pub struct FileEntry {
    pub bytes: u64,
    pub dir: u32,
    pub name: Box<OsStr>,
}

#[derive(Debug, Default, Clone, Serialize)]
pub struct Stats {
    pub bytes: u64,
    pub files: u64,
    pub dirs: u64,
    /// Entries that could not be read, mostly permission denied
    pub errors: u64,
    /// Mount points of other filesystems that were not entered
    pub other_fs: u64,
    /// Extra links of hardlinked files, not counted again
    pub hardlinks: u64,
    pub elapsed_ms: u64,
    pub cancelled: bool,
}

pub struct Tree {
    pub root: PathBuf,
    pub nodes: Vec<Node>,
    pub top_files: Vec<FileEntry>,
    pub candidates: Vec<u32>,
    pub stats: Stats,
}

#[derive(Debug, Clone, Default)]
pub struct Progress {
    pub bytes: u64,
    pub files: u64,
    pub dirs: u64,
    pub errors: u64,
    pub elapsed_ms: u64,
    /// Children of the root with what has been counted under them so far
    pub top: Vec<(String, u64)>,
}

struct Job {
    id: u32,
    path: PathBuf,
}

#[derive(Default)]
struct Arena {
    nodes: Vec<Node>,
    /// Which child of the root each node is under, NONE for the root itself
    slot: Vec<u32>,
    top_ids: Vec<u32>,
    top_bytes: Vec<u64>,
    candidates: Vec<u32>,
}

struct Shared {
    root_dev: u64,
    root_is_slash: bool,
    top_n: usize,
    queue: Mutex<Vec<Job>>,
    cv: Condvar,
    /// Jobs queued or running; the walk is over when it reaches zero
    pending: AtomicUsize,
    arena: Mutex<Arena>,
    inodes: [Mutex<HashSet<u64>>; SHARDS],
    bytes: AtomicU64,
    files: AtomicU64,
    dirs: AtomicU64,
    errors: AtomicU64,
    other_fs: AtomicU64,
    hardlinks: AtomicU64,
    cancel: AtomicBool,
    started: Instant,
}

type TopHeap = BinaryHeap<Reverse<(u64, u32, Box<OsStr>)>>;

fn push_top(heap: &mut TopHeap, n: usize, bytes: u64, dir: u32, name: &OsStr) {
    if n == 0 {
        return;
    }
    if heap.len() < n {
        heap.push(Reverse((bytes, dir, name.into())));
    } else if heap.peek().is_some_and(|Reverse((min, _, _))| bytes > *min) {
        heap.pop();
        heap.push(Reverse((bytes, dir, name.into())));
    }
}

fn node(name: Box<OsStr>, parent: u32, own: u64, mtime: i64) -> Node {
    Node {
        name,
        parent,
        own,
        total: 0,
        files: 0,
        all_files: 0,
        mtime,
        first_child: NONE,
        next_sibling: NONE,
        unreadable: false,
    }
}

impl Shared {
    fn next(&self) -> Option<Job> {
        let mut q = self.queue.lock().ok()?;
        loop {
            if let Some(j) = q.pop() {
                return Some(j);
            }
            if self.pending.load(Ordering::SeqCst) == 0 {
                return None;
            }
            q = self.cv.wait(q).ok()?;
        }
    }

    fn finish_one(&self) {
        if self.pending.fetch_sub(1, Ordering::SeqCst) == 1 {
            let _q = self.queue.lock();
            self.cv.notify_all();
        }
    }

    /// True for the first link of an inode seen in this scan
    fn first_link(&self, ino: u64) -> bool {
        self.inodes[ino as usize % SHARDS]
            .lock()
            .map(|mut s| s.insert(ino))
            .unwrap_or(true)
    }

    fn work(&self) -> TopHeap {
        let mut heap = TopHeap::new();
        while let Some(job) = self.next() {
            if !self.cancel.load(Ordering::Relaxed) {
                self.process(job, &mut heap);
            }
            self.finish_one();
        }
        heap
    }

    fn process(&self, job: Job, heap: &mut TopHeap) {
        let Ok(rd) = std::fs::read_dir(&job.path) else {
            self.errors.fetch_add(1, Ordering::Relaxed);
            if let Ok(mut a) = self.arena.lock() {
                a.nodes[job.id as usize].unreadable = true;
            }
            return;
        };
        let (mut own, mut files, mut sub_bytes) = (0u64, 0u64, 0u64);
        let mut subdirs: Vec<(OsString, u64, i64)> = Vec::new();
        for e in rd {
            let Ok(e) = e else {
                self.errors.fetch_add(1, Ordering::Relaxed);
                continue;
            };
            let Ok(ft) = e.file_type() else { continue };
            // lstat through the directory fd: a symlink is measured as itself and never followed
            let Ok(md) = e.metadata() else {
                self.errors.fetch_add(1, Ordering::Relaxed);
                continue;
            };
            if md.dev() != self.root_dev {
                self.other_fs.fetch_add(1, Ordering::Relaxed);
                continue;
            }
            let size = md.blocks() * 512;
            if ft.is_dir() {
                let name = e.file_name();
                if self.root_is_slash
                    && job.id == 0
                    && SKIP.iter().any(|s| OsStr::new(&s[1..]) == name)
                {
                    continue;
                }
                sub_bytes += size;
                subdirs.push((name, size, md.mtime()));
            } else {
                if md.nlink() > 1 && !self.first_link(md.ino()) {
                    self.hardlinks.fetch_add(1, Ordering::Relaxed);
                    continue;
                }
                own += size;
                files += 1;
                push_top(heap, self.top_n, size, job.id, &e.file_name());
            }
        }
        self.bytes.fetch_add(own + sub_bytes, Ordering::Relaxed);
        self.files.fetch_add(files, Ordering::Relaxed);
        self.dirs.fetch_add(subdirs.len() as u64, Ordering::Relaxed);

        let mut jobs = Vec::with_capacity(subdirs.len());
        {
            let Ok(mut a) = self.arena.lock() else { return };
            let slot = a.slot[job.id as usize];
            let n = &mut a.nodes[job.id as usize];
            n.own += own;
            n.files += files;
            if slot != NONE {
                a.top_bytes[slot as usize] += own + sub_bytes;
            }
            for (name, size, mtime) in subdirs {
                let id = a.nodes.len() as u32;
                let child_slot = if job.id == 0 {
                    a.top_ids.push(id);
                    a.top_bytes.push(size);
                    (a.top_bytes.len() - 1) as u32
                } else {
                    slot
                };
                if CANDIDATE_NAMES.iter().any(|c| OsStr::new(c) == name) {
                    a.candidates.push(id);
                }
                let path = job.path.join(&name);
                a.nodes
                    .push(node(name.into_boxed_os_str(), job.id, size, mtime));
                a.slot.push(child_slot);
                jobs.push(Job { id, path });
            }
        }
        if jobs.is_empty() {
            return;
        }
        self.pending.fetch_add(jobs.len(), Ordering::SeqCst);
        if let Ok(mut q) = self.queue.lock() {
            q.extend(jobs);
        }
        self.cv.notify_all();
    }

    fn progress(&self) -> Progress {
        let top = self
            .arena
            .lock()
            .map(|a| {
                a.top_ids
                    .iter()
                    .zip(&a.top_bytes)
                    .map(|(id, b)| {
                        (
                            a.nodes[*id as usize].name.to_string_lossy().into_owned(),
                            *b,
                        )
                    })
                    .collect()
            })
            .unwrap_or_default();
        Progress {
            bytes: self.bytes.load(Ordering::Relaxed),
            files: self.files.load(Ordering::Relaxed),
            dirs: self.dirs.load(Ordering::Relaxed),
            errors: self.errors.load(Ordering::Relaxed),
            elapsed_ms: self.started.elapsed().as_millis() as u64,
            top,
        }
    }
}

/// A scan running on its own threads
pub struct Scan {
    shared: Arc<Shared>,
    handle: Option<thread::JoinHandle<Tree>>,
}

impl Scan {
    pub fn start(root: &Path, top_n: usize) -> std::io::Result<Scan> {
        let root = std::fs::canonicalize(root)?;
        let md = std::fs::symlink_metadata(&root)?;
        if !md.is_dir() {
            return Err(std::io::Error::new(
                std::io::ErrorKind::NotADirectory,
                "not a directory",
            ));
        }
        let arena = Arena {
            nodes: vec![node(
                root.as_os_str().into(),
                NONE,
                md.blocks() * 512,
                md.mtime(),
            )],
            slot: vec![NONE],
            ..Arena::default()
        };
        let shared = Arc::new(Shared {
            root_dev: md.dev(),
            root_is_slash: root == Path::new("/"),
            top_n,
            queue: Mutex::new(vec![Job {
                id: 0,
                path: root.clone(),
            }]),
            cv: Condvar::new(),
            pending: AtomicUsize::new(1),
            arena: Mutex::new(arena),
            inodes: Default::default(),
            bytes: AtomicU64::new(md.blocks() * 512),
            files: AtomicU64::new(0),
            dirs: AtomicU64::new(0),
            errors: AtomicU64::new(0),
            other_fs: AtomicU64::new(0),
            hardlinks: AtomicU64::new(0),
            cancel: AtomicBool::new(false),
            started: Instant::now(),
        });
        let threads = thread::available_parallelism()
            .map(|n| n.get())
            .unwrap_or(4)
            .clamp(2, 16);
        let s = shared.clone();
        let handle = thread::Builder::new()
            .name("hx-storage-scan".into())
            .spawn(move || {
                let heaps: Vec<TopHeap> = thread::scope(|scope| {
                    let workers: Vec<_> = (0..threads).map(|_| scope.spawn(|| s.work())).collect();
                    workers.into_iter().filter_map(|w| w.join().ok()).collect()
                });
                finish(root, &s, heaps)
            })?;
        Ok(Scan {
            shared,
            handle: Some(handle),
        })
    }

    pub fn progress(&self) -> Progress {
        self.shared.progress()
    }

    pub fn cancel(&self) {
        self.shared.cancel.store(true, Ordering::Relaxed);
    }

    pub fn is_finished(&self) -> bool {
        self.handle.as_ref().is_none_or(|h| h.is_finished())
    }

    /// Blocks until the walk is over; a cancelled scan returns what it counted
    pub fn join(mut self) -> Option<Tree> {
        self.handle.take()?.join().ok()
    }
}

impl Drop for Scan {
    fn drop(&mut self) {
        self.cancel();
    }
}

pub fn scan(root: &Path, top_n: usize) -> std::io::Result<Tree> {
    Scan::start(root, top_n)?
        .join()
        .ok_or_else(|| std::io::Error::other("scan thread panicked"))
}

fn finish(root: PathBuf, s: &Shared, heaps: Vec<TopHeap>) -> Tree {
    let arena = std::mem::take(&mut *s.arena.lock().unwrap_or_else(|e| e.into_inner()));
    let mut nodes = arena.nodes;
    for n in nodes.iter_mut() {
        n.total = n.own;
        n.all_files = n.files;
    }
    // a child is always pushed after its parent, so one backward pass sums every subtree
    for i in (1..nodes.len()).rev() {
        let (total, files, p) = (nodes[i].total, nodes[i].all_files, nodes[i].parent as usize);
        nodes[p].total += total;
        nodes[p].all_files += files;
    }
    let mut order: Vec<u32> = (1..nodes.len() as u32).collect();
    order.sort_unstable_by(|a, b| {
        let (x, y) = (&nodes[*a as usize], &nodes[*b as usize]);
        x.parent.cmp(&y.parent).then(y.total.cmp(&x.total))
    });
    for c in order.into_iter().rev() {
        let p = nodes[c as usize].parent as usize;
        nodes[c as usize].next_sibling = nodes[p].first_child;
        nodes[p].first_child = c;
    }
    let mut top_files: Vec<FileEntry> = heaps
        .into_iter()
        .flat_map(|h| h.into_vec())
        .map(|Reverse((bytes, dir, name))| FileEntry { bytes, dir, name })
        .collect();
    top_files.sort_unstable_by_key(|f| Reverse(f.bytes));
    top_files.truncate(s.top_n);
    let stats = Stats {
        bytes: nodes.first().map_or(0, |n| n.total),
        files: s.files.load(Ordering::Relaxed),
        dirs: s.dirs.load(Ordering::Relaxed),
        errors: s.errors.load(Ordering::Relaxed),
        other_fs: s.other_fs.load(Ordering::Relaxed),
        hardlinks: s.hardlinks.load(Ordering::Relaxed),
        elapsed_ms: s.started.elapsed().as_millis() as u64,
        cancelled: s.cancel.load(Ordering::Relaxed),
    };
    Tree {
        root,
        nodes,
        top_files,
        candidates: arena.candidates,
        stats,
    }
}
