#include "core/storage/scan.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <queue>
#include <tuple>
#include <sys/stat.h>
#include <unistd.h>

#include "core/json.h"

namespace hx::storage {
namespace {

// Kernel and runtime trees, skipped when scanning /
constexpr const char *kSkip[] = {"proc", "sys", "dev", "run"};
constexpr std::size_t kShards = 16;

struct Job {
    std::uint32_t id;
    std::string path;
};

struct Top {
    std::uint64_t bytes;
    std::uint32_t dir;
    std::string name;
    bool operator>(const Top &o) const {
        return std::tie(bytes, dir, name) > std::tie(o.bytes, o.dir, o.name);
    }
};
using TopHeap = std::priority_queue<Top, std::vector<Top>, std::greater<Top>>;

void pushTop(TopHeap &heap, std::size_t n, std::uint64_t bytes, std::uint32_t dir, const char *name) {
    if (n == 0)
        return;
    if (heap.size() < n) {
        heap.push({bytes, dir, name});
    } else if (bytes > heap.top().bytes) {
        heap.pop();
        heap.push({bytes, dir, name});
    }
}

std::string ioError(int e) { return std::string(std::strerror(e)) + " (os error " + std::to_string(e) + ")"; }

} // namespace

struct Scan::Shared {
    dev_t rootDev;
    bool rootIsSlash;
    std::size_t topN;
    std::mutex qmu;
    std::condition_variable cv;
    std::vector<Job> queue;
    // jobs queued or running; the walk is over when it reaches zero
    std::atomic<std::size_t> pending{1};
    std::mutex amu;
    std::vector<Node> nodes;
    // which child of the root each node is under, kNone for the root itself
    std::vector<std::uint32_t> slot;
    std::vector<std::uint32_t> topIds;
    std::vector<std::uint64_t> topBytes;
    std::vector<std::uint32_t> candidates;
    std::array<std::mutex, kShards> inodeMu;
    std::array<std::unordered_set<ino_t>, kShards> inodes;
    std::atomic<std::uint64_t> bytes{0}, files{0}, dirs{0}, errors{0}, otherFs{0}, hardlinks{0};
    std::atomic<bool> cancel{false};
    std::atomic<bool> done{false};
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();

    std::optional<Job> next() {
        std::unique_lock lk(qmu);
        while (true) {
            if (!queue.empty()) {
                Job j = std::move(queue.back());
                queue.pop_back();
                return j;
            }
            if (pending.load() == 0)
                return std::nullopt;
            cv.wait(lk);
        }
    }

    void finishOne() {
        if (pending.fetch_sub(1) == 1) {
            std::lock_guard lk(qmu);
            cv.notify_all();
        }
    }

    bool firstLink(ino_t ino) {
        auto i = std::size_t(ino) % kShards;
        std::lock_guard lk(inodeMu[i]);
        return inodes[i].insert(ino).second;
    }

    TopHeap work() {
        TopHeap heap;
        while (auto job = next()) {
            if (!cancel.load(std::memory_order_relaxed))
                process(*job, heap);
            finishOne();
        }
        return heap;
    }

    void process(const Job &job, TopHeap &heap) {
        int fd = ::open(job.path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        DIR *d = fd >= 0 ? ::fdopendir(fd) : nullptr;
        if (!d) {
            if (fd >= 0)
                ::close(fd);
            errors.fetch_add(1, std::memory_order_relaxed);
            std::lock_guard lk(amu);
            nodes[job.id].unreadable = true;
            return;
        }
        std::uint64_t own = 0, nfiles = 0, subBytes = 0;
        struct Sub {
            std::string name;
            std::uint64_t size;
            std::int64_t mtime;
        };
        std::vector<Sub> subdirs;
        errno = 0;
        while (auto *e = ::readdir(d)) {
            const char *n = e->d_name;
            if (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0)))
                continue;
            struct stat st;
            // lstat through the directory fd: a symlink is measured as itself and never followed
            if (::fstatat(::dirfd(d), n, &st, AT_SYMLINK_NOFOLLOW) != 0) {
                errors.fetch_add(1, std::memory_order_relaxed);
                continue;
            }
            if (st.st_dev != rootDev) {
                otherFs.fetch_add(1, std::memory_order_relaxed);
                continue;
            }
            std::uint64_t size = std::uint64_t(st.st_blocks) * 512;
            if (S_ISDIR(st.st_mode)) {
                if (rootIsSlash && job.id == 0 &&
                    std::any_of(std::begin(kSkip), std::end(kSkip), [&](const char *s) { return !std::strcmp(s, n); }))
                    continue;
                subBytes += size;
                subdirs.push_back({n, size, st.st_mtim.tv_sec});
            } else {
                if (st.st_nlink > 1 && !firstLink(st.st_ino)) {
                    hardlinks.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                own += size;
                nfiles += 1;
                pushTop(heap, topN, size, job.id, n);
            }
        }
        ::closedir(d);
        bytes.fetch_add(own + subBytes, std::memory_order_relaxed);
        files.fetch_add(nfiles, std::memory_order_relaxed);
        dirs.fetch_add(subdirs.size(), std::memory_order_relaxed);

        std::vector<Job> jobs;
        jobs.reserve(subdirs.size());
        {
            std::lock_guard lk(amu);
            auto s = slot[job.id];
            nodes[job.id].own += own;
            nodes[job.id].files += nfiles;
            if (s != kNone)
                topBytes[s] += own + subBytes;
            for (auto &sub : subdirs) {
                auto id = std::uint32_t(nodes.size());
                std::uint32_t childSlot = s;
                if (job.id == 0) {
                    topIds.push_back(id);
                    topBytes.push_back(sub.size);
                    childSlot = std::uint32_t(topBytes.size() - 1);
                }
                if (std::any_of(std::begin(kCandidateNames), std::end(kCandidateNames),
                                [&](const char *c) { return sub.name == c; }))
                    candidates.push_back(id);
                std::string path = job.path == "/" ? "/" + sub.name : job.path + "/" + sub.name;
                Node nd;
                nd.name = std::move(sub.name);
                nd.parent = job.id;
                nd.own = sub.size;
                nd.mtime = sub.mtime;
                nodes.push_back(std::move(nd));
                slot.push_back(childSlot);
                jobs.push_back({id, std::move(path)});
            }
        }
        if (jobs.empty())
            return;
        pending.fetch_add(jobs.size());
        {
            std::lock_guard lk(qmu);
            for (auto &j : jobs)
                queue.push_back(std::move(j));
        }
        cv.notify_all();
    }
};

std::unique_ptr<Scan> Scan::start(const std::string &rootIn, std::size_t topN, std::string *err) {
    char real[PATH_MAX];
    if (!::realpath(rootIn.c_str(), real)) {
        if (err)
            *err = ioError(errno);
        return nullptr;
    }
    std::string root = real;
    struct stat st;
    if (::lstat(root.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
        if (err)
            *err = "not a directory";
        return nullptr;
    }
    auto s = std::make_shared<Shared>();
    s->rootDev = st.st_dev;
    s->rootIsSlash = root == "/";
    s->topN = topN;
    s->queue.push_back({0, root});
    Node rootNode;
    rootNode.name = root;
    rootNode.own = std::uint64_t(st.st_blocks) * 512;
    rootNode.mtime = st.st_mtim.tv_sec;
    s->nodes.push_back(std::move(rootNode));
    s->slot.push_back(kNone);
    s->bytes = std::uint64_t(st.st_blocks) * 512;

    auto scan = std::unique_ptr<Scan>(new Scan);
    scan->s_ = s;
    unsigned threads = std::clamp(std::thread::hardware_concurrency(), 2u, 16u);
    scan->thread_ = std::thread([scan = scan.get(), s, root, threads] {
        std::vector<TopHeap> heaps(threads);
        {
            std::vector<std::thread> workers;
            for (unsigned i = 0; i < threads; ++i)
                workers.emplace_back([&, i] { heaps[i] = s->work(); });
            for (auto &w : workers)
                w.join();
        }
        Tree t;
        t.root = root;
        {
            std::lock_guard lk(s->amu);
            t.nodes = std::move(s->nodes);
            t.candidates = std::move(s->candidates);
        }
        auto &nodes = t.nodes;
        for (auto &n : nodes) {
            n.total = n.own;
            n.allFiles = n.files;
        }
        // a child is always pushed after its parent, so one backward pass sums every subtree
        for (std::size_t i = nodes.size(); i-- > 1;) {
            auto p = nodes[i].parent;
            nodes[p].total += nodes[i].total;
            nodes[p].allFiles += nodes[i].allFiles;
        }
        std::vector<std::uint32_t> order(nodes.size() > 0 ? nodes.size() - 1 : 0);
        for (std::size_t i = 0; i < order.size(); ++i)
            order[i] = std::uint32_t(i + 1);
        std::sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) {
            if (nodes[a].parent != nodes[b].parent)
                return nodes[a].parent < nodes[b].parent;
            return nodes[a].total > nodes[b].total;
        });
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            auto p = nodes[*it].parent;
            nodes[*it].nextSibling = nodes[p].firstChild;
            nodes[p].firstChild = *it;
        }
        for (auto &h : heaps)
            for (; !h.empty(); h.pop())
                t.topFiles.push_back({h.top().bytes, h.top().dir, h.top().name});
        std::sort(t.topFiles.begin(), t.topFiles.end(),
                  [](const FileEntry &a, const FileEntry &b) { return a.bytes > b.bytes; });
        if (t.topFiles.size() > s->topN)
            t.topFiles.resize(s->topN);
        t.stats = Stats{nodes.empty() ? 0 : nodes[0].total,
                        s->files.load(),
                        s->dirs.load(),
                        s->errors.load(),
                        s->otherFs.load(),
                        s->hardlinks.load(),
                        std::uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::steady_clock::now() - s->started)
                                          .count()),
                        s->cancel.load()};
        scan->result_ = std::move(t);
        s->done.store(true);
    });
    return scan;
}

Scan::~Scan() {
    cancel();
    if (thread_.joinable())
        thread_.join();
}

Progress Scan::progress() const {
    Progress p;
    {
        std::lock_guard lk(s_->amu);
        for (std::size_t i = 0; i < s_->topIds.size(); ++i)
            p.top.emplace_back(s_->nodes.size() > s_->topIds[i] ? s_->nodes[s_->topIds[i]].name : std::string(),
                               s_->topBytes[i]);
    }
    p.bytes = s_->bytes.load(std::memory_order_relaxed);
    p.files = s_->files.load(std::memory_order_relaxed);
    p.dirs = s_->dirs.load(std::memory_order_relaxed);
    p.errors = s_->errors.load(std::memory_order_relaxed);
    p.elapsedMs = std::uint64_t(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - s_->started).count());
    return p;
}

void Scan::cancel() { s_->cancel.store(true, std::memory_order_relaxed); }

bool Scan::isFinished() const { return s_->done.load(); }

Tree Scan::join() {
    if (thread_.joinable())
        thread_.join();
    return result_ ? std::move(*result_) : Tree{};
}

std::optional<Tree> scan(const std::string &root, std::size_t topN, std::string *err) {
    auto s = Scan::start(root, topN, err);
    if (!s)
        return std::nullopt;
    return s->join();
}

} // namespace hx::storage
