#include "core/disk_map/disk_map.h"

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <unordered_set>

namespace hx::disk_map {

std::string Node::path() const {
    std::vector<const Node *> chain;
    for (const Node *n = this; n; n = n->parent)
        chain.push_back(n);
    std::string p = chain.back()->name;
    for (auto it = chain.rbegin() + 1; it != chain.rend(); ++it) {
        if (p.empty() || p.back() != '/')
            p += '/';
        p += (*it)->name;
    }
    return p;
}

namespace {

struct Task {
    Node *node;
    std::string path;
};

struct Shared {
    Shared(const ScanOptions &o, Progress &p) : opt(o), pr(p) {}
    const ScanOptions &opt;
    Progress &pr;
    dev_t dev = 0;
    std::mutex m;
    std::condition_variable cv;
    std::deque<Task> queue;
    int active = 0;
    std::mutex linkM;
    std::unordered_set<uint64_t> links; // (dev,ino) hash of files with nlink > 1
};

bool skipped(const ScanOptions &o, const std::string &p) {
    return std::find(o.skip.begin(), o.skip.end(), p) != o.skip.end();
}

void scanDir(Shared &s, const Task &t, std::vector<Task> &out) {
    int fd = ::open(t.path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        s.pr.errors++;
        return;
    }
    DIR *d = ::fdopendir(fd);
    if (!d) {
        ::close(fd);
        s.pr.errors++;
        return;
    }
    s.pr.dirs++;
    Node *n = t.node;
    while (dirent *e = ::readdir(d)) {
        if (s.pr.cancel.load(std::memory_order_relaxed))
            break;
        const char *nm = e->d_name;
        if (nm[0] == '.' && (nm[1] == 0 || (nm[1] == '.' && nm[2] == 0)))
            continue;
        struct stat st;
        if (::fstatat(fd, nm, &st, AT_SYMLINK_NOFOLLOW) != 0) {
            s.pr.errors++;
            continue;
        }
        const uint64_t bytes = uint64_t(st.st_blocks) * 512;
        if (S_ISDIR(st.st_mode)) {
            std::string child = t.path;
            if (child.back() != '/')
                child += '/';
            child += nm;
            if (s.opt.oneFilesystem && st.st_dev != s.dev)
                continue;
            if (skipped(s.opt, child))
                continue;
            auto c = std::make_unique<Node>();
            c->name = nm;
            c->parent = n;
            c->dir = true;
            c->size = bytes; // the directory entry itself
            out.push_back({c.get(), std::move(child)});
            n->children.push_back(std::move(c));
        } else {
            if (st.st_nlink > 1 && !S_ISLNK(st.st_mode)) {
                const uint64_t key = (uint64_t(st.st_dev) << 40) ^ uint64_t(st.st_ino);
                std::lock_guard g(s.linkM);
                if (!s.links.insert(key).second)
                    continue;
            }
            s.pr.files++;
            s.pr.bytes += bytes;
            if (bytes >= s.opt.keepFileBytes) {
                auto c = std::make_unique<Node>();
                c->name = nm;
                c->parent = n;
                c->size = bytes;
                c->files = 1;
                n->children.push_back(std::move(c));
            } else {
                n->smallBytes += bytes;
                n->smallCount++;
            }
        }
    }
    ::closedir(d);
}

void worker(Shared &s) {
    std::vector<Task> out;
    for (;;) {
        Task t;
        {
            std::unique_lock lk(s.m);
            s.cv.wait(lk, [&] { return !s.queue.empty() || s.active == 0 || s.pr.cancel.load(); });
            if (s.pr.cancel.load() || (s.queue.empty() && s.active == 0)) {
                s.cv.notify_all();
                return;
            }
            t = std::move(s.queue.front());
            s.queue.pop_front();
            s.active++;
        }
        out.clear();
        scanDir(s, t, out);
        {
            std::lock_guard lk(s.m);
            // Depth-first-ish: newest dirs first keeps memory of the queue small.
            for (auto &o : out)
                s.queue.push_front(std::move(o));
            s.active--;
        }
        s.cv.notify_all();
    }
}

void finish(Node &root) {
    // Iterative post-order: sum sizes, sort children.
    std::vector<std::pair<Node *, bool>> st{{&root, false}};
    while (!st.empty()) {
        auto [n, done] = st.back();
        st.pop_back();
        if (!done) {
            st.push_back({n, true});
            for (auto &c : n->children)
                if (c->dir)
                    st.push_back({c.get(), false});
            continue;
        }
        uint64_t sz = n->size + n->smallBytes, files = n->smallCount;
        for (auto &c : n->children) {
            sz += c->size;
            files += c->files;
        }
        n->size = sz;
        n->files = files;
        std::sort(n->children.begin(), n->children.end(), [](auto &a, auto &b) { return a->size > b->size; });
    }
}

} // namespace

std::unique_ptr<Node> scan(const ScanOptions &opt, Progress &pr) {
    struct stat st;
    if (::stat(opt.root.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
        return nullptr;
    auto root = std::make_unique<Node>();
    root->name = opt.root;
    root->dir = true;
    Shared s(opt, pr);
    s.dev = st.st_dev;
    s.queue.push_back({root.get(), opt.root});
    unsigned n = opt.threads ? opt.threads : std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
    std::vector<std::thread> ts;
    for (unsigned i = 0; i < n; ++i)
        ts.emplace_back([&] { worker(s); });
    for (auto &t : ts)
        t.join();
    finish(*root);
    return root;
}

std::string formatBytes(uint64_t b) {
    const char *u[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB"};
    double v = double(b);
    int i = 0;
    while (v >= 1024.0 && i < 5) {
        v /= 1024.0;
        ++i;
    }
    char buf[32];
    std::snprintf(buf, sizeof buf, i == 0 ? "%.0f %s" : (v >= 100 ? "%.0f %s" : "%.1f %s"), v, u[i]);
    return buf;
}

} // namespace hx::disk_map
