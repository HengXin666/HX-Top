use std::ffi::CString;
use std::fs;
use std::os::unix::fs::{MetadataExt, PermissionsExt, symlink};
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::atomic::{AtomicU32, Ordering};

use super::clean::{self, Env, Mode};
use super::scan::{self, Scan};
use super::suggest::{self, Suggestion};

static SEQ: AtomicU32 = AtomicU32::new(0);

struct Tmp(PathBuf);

impl Tmp {
    fn new(tag: &str) -> Tmp {
        let p = std::env::temp_dir().join(format!(
            "hx-top-test-{tag}-{}-{}",
            std::process::id(),
            SEQ.fetch_add(1, Ordering::Relaxed)
        ));
        let _ = fs::remove_dir_all(&p);
        fs::create_dir_all(&p).unwrap();
        Tmp(fs::canonicalize(&p).unwrap())
    }
}

impl Drop for Tmp {
    fn drop(&mut self) {
        // directories made unreadable by a test get their permissions back so they can be removed
        let _ = Command::new("chmod")
            .arg("-R")
            .arg("u+rwx")
            .arg(&self.0)
            .status();
        let _ = fs::remove_dir_all(&self.0);
    }
}

fn write(p: &Path, bytes: usize) {
    fs::create_dir_all(p.parent().unwrap()).unwrap();
    fs::write(p, vec![7u8; bytes]).unwrap();
}

fn blocks(p: &Path) -> u64 {
    fs::symlink_metadata(p).unwrap().blocks() * 512
}

fn age(p: &Path, days: i64) {
    let t = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap()
        .as_secs() as i64
        - days * 86400;
    let ts = [
        libc::timespec {
            tv_sec: t,
            tv_nsec: 0,
        },
        libc::timespec {
            tv_sec: t,
            tv_nsec: 0,
        },
    ];
    let c = CString::new(p.as_os_str().as_encoded_bytes()).unwrap();
    // SAFETY: valid path and two timespecs, as utimensat expects
    assert_eq!(
        unsafe { libc::utimensat(libc::AT_FDCWD, c.as_ptr(), ts.as_ptr(), 0) },
        0
    );
}

#[test]
fn scan_counts_blocks_and_hardlinks_once() {
    let t = Tmp::new("scan");
    let root = &t.0;
    write(&root.join("a/big"), 1 << 20);
    write(&root.join("a/b/small"), 100);
    fs::create_dir_all(root.join("c")).unwrap();
    fs::hard_link(root.join("a/big"), root.join("c/link")).unwrap();
    let tree = scan::scan(root, 5).unwrap();

    assert_eq!(tree.stats.hardlinks, 1);
    assert_eq!(tree.stats.files, 2);
    let expect = [
        root.as_path(),
        &root.join("a"),
        &root.join("a/b"),
        &root.join("c"),
    ]
    .iter()
    .map(|d| blocks(d))
    .sum::<u64>()
        + blocks(&root.join("a/big"))
        + blocks(&root.join("a/b/small"));
    assert_eq!(tree.stats.bytes, expect);
    let a = tree.find(&root.join("a")).unwrap();
    assert_eq!(tree.node(a).all_files, 2);
    assert_eq!(tree.children(0).next(), Some(a), "largest child first");
    assert_eq!(tree.path(a), root.join("a"));
    assert_eq!(tree.file_path(&tree.top_files[0]), root.join("a/big"));
}

#[test]
fn scan_never_follows_symlinks() {
    let t = Tmp::new("symlink");
    let outside = Tmp::new("symlink-target");
    write(&outside.0.join("huge"), 4 << 20);
    fs::create_dir_all(t.0.join("d")).unwrap();
    symlink(&outside.0, t.0.join("d/to-dir")).unwrap();
    symlink(outside.0.join("huge"), t.0.join("to-file")).unwrap();
    let tree = scan::scan(&t.0, 5).unwrap();
    assert!(tree.stats.bytes < 1 << 20, "{}", tree.stats.bytes);
    assert_eq!(tree.stats.files, 2, "links are counted as themselves");
    assert!(tree.find(&t.0.join("d/to-dir")).is_none());
}

#[test]
fn scan_survives_unreadable_dirs() {
    if unsafe { libc::geteuid() } == 0 {
        return;
    }
    let t = Tmp::new("perm");
    write(&t.0.join("open/f"), 10);
    write(&t.0.join("locked/secret"), 10);
    fs::set_permissions(t.0.join("locked"), fs::Permissions::from_mode(0o000)).unwrap();
    let tree = scan::scan(&t.0, 5).unwrap();
    assert_eq!(tree.stats.errors, 1);
    let locked = tree.find(&t.0.join("locked")).unwrap();
    assert!(tree.node(locked).unreadable);
    assert_eq!(tree.stats.files, 1);
}

#[test]
fn scan_can_be_cancelled() {
    let t = Tmp::new("cancel");
    for i in 0..500 {
        write(&t.0.join(format!("d{i}/e/f")), 10);
    }
    let s = Scan::start(&t.0, 0).unwrap();
    s.cancel();
    let tree = s.join().unwrap();
    // a small walk on a fast machine can end before the flag lands; then it must be whole
    assert!(
        tree.stats.cancelled || tree.stats.files == 500,
        "neither cancelled nor complete: {} files",
        tree.stats.files
    );
}

/// Runs inside a private mount namespace started by cross_device_boundary_is_skipped
#[test]
fn cross_device_child() {
    let Some(dir) = std::env::var_os("HX_TOP_XDEV_DIR") else {
        return;
    };
    let tree = scan::scan(Path::new(&dir), 0).unwrap();
    assert_eq!(tree.stats.other_fs, 1);
    assert!(tree.stats.bytes < 1 << 20, "{}", tree.stats.bytes);
}

#[test]
fn cross_device_boundary_is_skipped() {
    let t = Tmp::new("xdev");
    fs::create_dir_all(t.0.join("mnt")).unwrap();
    let exe = std::env::current_exe().unwrap();
    let script = r#"mount -t tmpfs hxtest "$1/mnt" && head -c 4194304 /dev/zero > "$1/mnt/big" && exec "$2" --exact hx::storage::tests::cross_device_child --test-threads 1"#;
    let probe = Command::new("unshare").args(["-rm", "true"]).status();
    if !probe.is_ok_and(|s| s.success()) {
        eprintln!("skipped: unprivileged mount namespaces are not available");
        return;
    }
    let status = Command::new("unshare")
        .args(["-rm", "sh", "-c", script, "sh"])
        .arg(&t.0)
        .arg(&exe)
        .env("HX_TOP_XDEV_DIR", &t.0)
        .status()
        .unwrap();
    assert!(status.success());
}

fn git(dir: &Path, args: &[&str]) {
    let ok = Command::new("git")
        .arg("-C")
        .arg(dir)
        .args([
            "-c",
            "user.name=t",
            "-c",
            "user.email=t@t",
            "-c",
            "init.defaultBranch=main",
        ])
        .args(args)
        .output()
        .unwrap()
        .status
        .success();
    assert!(ok, "git {args:?}");
}

#[test]
fn rules_find_caches_and_old_artifacts_only() {
    let t = Tmp::new("rules");
    let home = &t.0;
    write(&home.join(".cache/pip/http/x"), 5000);
    let proj = home.join("code/proj");
    write(&proj.join("Cargo.toml"), 10);
    fs::create_dir_all(proj.join(".git")).unwrap();
    write(&proj.join("target/debug/bin"), 9000);
    let fresh = home.join("code/fresh");
    write(&fresh.join("Cargo.toml"), 10);
    fs::create_dir_all(fresh.join(".git")).unwrap();
    write(&fresh.join("target/debug/bin"), 9000);
    write(&home.join("code/notcargo/target/x"), 9000);
    // old build output, but the repository was committed to just now
    let active = home.join("code/active");
    write(&active.join("Cargo.toml"), 10);
    write(&active.join(".git/index"), 10);
    write(&active.join("target/debug/bin"), 9000);
    let web = home.join("code/web");
    write(&web.join("package.json"), 10);
    fs::create_dir_all(web.join(".git")).unwrap();
    write(&web.join("node_modules/dep/package.json"), 10);
    write(&web.join("node_modules/dep/node_modules/inner/f"), 100);
    write(&web.join("node_modules/dep/build/out"), 100);
    for d in [
        proj.join("target/debug"),
        proj.join("target"),
        proj.join(".git"),
        proj.clone(),
        active.join("target/debug"),
        active.join("target"),
        active.join(".git"),
        active.clone(),
        web.join("node_modules/dep/node_modules"),
        web.join("node_modules/dep/build"),
        web.join("node_modules/dep"),
        web.join("node_modules"),
        web.join(".git"),
        web.clone(),
    ] {
        age(&d, 60);
    }

    let tree = scan::scan(home, 0).unwrap();
    let list = suggest::suggest(Some(&tree), home);
    let by_rule = |r: &str| list.iter().filter(|s| s.rule == r).collect::<Vec<_>>();
    let pip = by_rule("pip");
    assert_eq!(pip.len(), 1);
    assert!(pip[0].bytes >= 5000 && pip[0].permanent_ok && pip[0].regenerable);
    let targets = by_rule("rust-target");
    assert_eq!(targets.len(), 1, "{list:#?}");
    assert_eq!(targets[0].path, proj.join("target"));
    let nm = by_rule("node-modules");
    assert_eq!(
        nm.len(),
        1,
        "nested node_modules is covered by the outer one"
    );
    assert!(
        by_rule("web-build").is_empty(),
        "build inside node_modules is skipped"
    );
    assert!(
        list.iter()
            .all(|s| s.path != home.join("code/notcargo/target"))
    );
    // ids are stable for the same path
    assert_eq!(suggest::suggest(Some(&tree), home)[0].id, list[0].id);
}

#[test]
fn worktree_needs_clean_and_merged() {
    let t = Tmp::new("wt");
    let repo = t.0.join("repo");
    fs::create_dir_all(&repo).unwrap();
    git(&repo, &["init", "-q"]);
    write(&repo.join("a"), 1);
    git(&repo, &["add", "a"]);
    git(&repo, &["commit", "-qm", "a"]);
    let wt = repo.join(".hxoa-wt/one");
    git(
        &repo,
        &["worktree", "add", "-q", "-b", "one", wt.to_str().unwrap()],
    );
    assert_eq!(suggest::worktree_is_done(&wt), Ok(()));
    write(&wt.join("dirty"), 1);
    assert_eq!(suggest::worktree_is_done(&wt), Err("有未提交的改动"));
    git(&wt, &["add", "dirty"]);
    git(&wt, &["commit", "-qm", "d"]);
    assert_eq!(suggest::worktree_is_done(&wt), Err("分支还没合进主线"));
}

fn env(home: &Path) -> Env {
    Env {
        home: home.to_path_buf(),
        uid: unsafe { libc::getuid() },
        trash: home.join(".local/share/Trash"),
        log: home.join(".local/state/hx-top/clean.log"),
    }
}

fn item(path: PathBuf, permanent_ok: bool) -> Suggestion {
    Suggestion {
        id: "t".into(),
        rule: "pip",
        title: "",
        what: "",
        path,
        bytes: 42,
        risk: super::rules::Risk::Low,
        regenerable: true,
        permanent_ok,
        trash_ok: true,
        info_only: false,
        note: None,
    }
}

#[test]
fn safety_refuses_what_it_must() {
    let t = Tmp::new("safety");
    let home = t.0.join("home");
    let env = env(&home);
    write(&home.join("repo/.git/objects/x"), 1);
    write(&home.join("real/f"), 1);
    symlink(home.join("real"), home.join("link")).unwrap();
    let refuse = |p: PathBuf, mode, ok| clean::refusal(&p, mode, &item(p.clone(), ok), &env);

    assert!(
        refuse(home.join("repo/.git/objects"), Mode::Trash, true)
            .unwrap()
            .contains(".git")
    );
    assert!(
        refuse(home.join("link"), Mode::Trash, true)
            .unwrap()
            .contains("符号链接")
    );
    assert!(
        refuse(home.join("link/f"), Mode::Trash, true)
            .unwrap()
            .contains("符号链接")
    );
    assert!(refuse(PathBuf::from("/etc/hostname"), Mode::Trash, true).is_some());
    assert!(refuse(PathBuf::from("/usr"), Mode::Permanent, true).is_some());
    assert!(refuse(home.clone(), Mode::Trash, true).is_some());
    assert!(refuse(home.join("real/../real"), Mode::Trash, true).is_some());
    assert!(
        refuse(home.join("real"), Mode::Permanent, false)
            .unwrap()
            .contains("回收站")
    );
    assert_eq!(refuse(home.join("real"), Mode::Trash, false), None);
    let mut info = item(home.join("real"), true);
    info.info_only = true;
    assert!(clean::refusal(&info.path.clone(), Mode::Trash, &info, &env).is_some());
}

#[test]
fn trash_follows_the_spec_and_logs() {
    let t = Tmp::new("trash");
    let home = t.0.join("home");
    let env = env(&home);
    write(&home.join(".cache/pip/a b/x"), 10);
    write(&home.join("dup/.cache/pip/z"), 10);
    let report = clean::clean(&[item(home.join(".cache/pip"), true)], Mode::Trash, &env);
    assert!(
        report.refused.is_empty() && report.failed.is_empty(),
        "{report:?}"
    );
    assert!(!home.join(".cache/pip").exists());
    assert!(env.trash.join("files/pip/a b/x").exists());
    let info = fs::read_to_string(env.trash.join("info/pip.trashinfo")).unwrap();
    assert!(info.contains(&format!("Path={}/.cache/pip\n", home.display())));
    assert!(info.contains("DeletionDate="));
    // a second item with the same name gets a numbered slot
    clean::clean(
        &[item(home.join("dup/.cache/pip"), true)],
        Mode::Trash,
        &env,
    );
    assert!(env.trash.join("files/pip.2/z").exists());
    let log = fs::read_to_string(&env.log).unwrap();
    assert_eq!(log.lines().count(), 2);
    assert!(log.contains(" trash 42 "));

    // emptying the trash removes its contents but keeps the folders
    let mut empty = item(env.trash.clone(), true);
    empty.rule = "trash";
    empty.trash_ok = false;
    let r = clean::clean(std::slice::from_ref(&empty), Mode::Trash, &env);
    assert_eq!(r.refused.len(), 1);
    let r = clean::clean(&[empty], Mode::Permanent, &env);
    assert!(r.failed.is_empty() && r.refused.is_empty(), "{r:?}");
    assert!(env.trash.join("files").is_dir());
    assert_eq!(fs::read_dir(env.trash.join("files")).unwrap().count(), 0);
}
