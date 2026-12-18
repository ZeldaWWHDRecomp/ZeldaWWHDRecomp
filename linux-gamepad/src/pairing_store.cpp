#include "pairing_store.h"

#include "remote_pad/pairing.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <random>
#include <sstream>

namespace gamepad {
using remote_pad::Bytes16;

namespace {

bool absolute(const char* p) { return p && p[0] == '/'; }

std::string err(const std::string& what, int e) { return what + ": " + strerror(e); }

// dir exists as a real directory of ours that nobody else can write, made 0700 if missing
bool own_dir(const std::string& dir, bool create, std::string* error) {
    struct stat st{};
    if (lstat(dir.c_str(), &st) != 0) {
        if (errno != ENOENT || !create) { *error = err(dir, errno); return false; }
        if (mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST) { *error = err(dir, errno); return false; }
        if (lstat(dir.c_str(), &st) != 0) { *error = err(dir, errno); return false; }
    }
    if (!S_ISDIR(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 022)) {
        *error = dir + ": not a directory of this user's alone";
        return false;
    }
    return true;
}

}  // namespace

std::optional<std::string> PairingStore::default_dir() {
    const char* xdg = getenv("XDG_CONFIG_HOME");
    if (absolute(xdg)) return std::string(xdg) + "/wwhd-gamepad";
    const char* home = getenv("HOME");
    if (absolute(home)) return std::string(home) + "/.config/wwhd-gamepad";
    return std::nullopt;
}

bool PairingStore::valid_label(const std::string& l) {
    return !l.empty() && l.size() <= 253 && std::all_of(l.begin(), l.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("._:%[]-", c);
    });
}

bool PairingStore::load(std::string* error) {
    id_.reset();
    tokens_.clear();
    struct stat dir_st{};
    if (lstat(dir_.c_str(), &dir_st) == 0 && !own_dir(dir_, false, error)) return false;  // as save() checks it
    const int fd = open(path().c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        if (errno == ENOENT) return true;
        *error = errno == ELOOP ? path() + ": a symbolic link, refused" : err(path(), errno);
        return false;
    }
    struct stat st{};
    std::string text;
    bool ok = fstat(fd, &st) == 0;
    if (!ok) *error = err(path(), errno);
    else if (!S_ISREG(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 077)) {
        *error = path() + ": not a file of this user's alone (it must be mode 0600), refused";
        ok = false;
    } else if (size_t(st.st_size) > kMaxBytes) {
        *error = path() + ": too large, refused";
        ok = false;
    } else {
        text.resize(size_t(st.st_size));
        size_t got = 0;
        while (got < text.size()) {
            const ssize_t n = read(fd, text.data() + got, text.size() - got);
            if (n <= 0) break;
            got += size_t(n);
        }
        text.resize(got);
    }
    close(fd);
    if (!ok) return false;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream f(line);
        std::string kind, a, b, extra;
        f >> kind >> a >> b >> extra;
        Bytes16 k{};
        if (kind == "id" && b.empty() && remote_pad::parse_hex(a, k)) {
            id_ = k;
        } else if (kind == "token" && extra.empty() && valid_label(a) && remote_pad::parse_hex(b, k)) {
            std::erase_if(tokens_, [&](const auto& t) { return t.first == a; });
            tokens_.emplace_back(a, k);
            if (tokens_.size() > kMaxTokens) tokens_.erase(tokens_.begin());
        }  // anything else: skipped
    }
    return true;
}

bool PairingStore::id(Bytes16* out, std::string* error) {
    if (!id_) {
        Bytes16 k{};
        std::random_device rd;  // the system's entropy source
        for (size_t i = 0; i < k.size(); i += 4) {
            const uint32_t v = rd();
            for (size_t j = 0; j < 4; j++) k[i + j] = uint8_t(v >> (8 * j));
        }
        id_ = k;
        if (!save(error)) return false;
    }
    *out = *id_;
    return true;
}

std::optional<Bytes16> PairingStore::token(const std::string& label) const {
    for (const auto& t : tokens_)
        if (t.first == label) return t.second;
    return std::nullopt;
}

bool PairingStore::set_token(const std::string& label, const Bytes16& token, std::string* error) {
    if (!valid_label(label)) {
        *error = "not an address: the token is not kept";
        return false;
    }
    std::erase_if(tokens_, [&](const auto& t) { return t.first == label; });
    tokens_.emplace_back(label, token);
    if (tokens_.size() > kMaxTokens) tokens_.erase(tokens_.begin());
    return save(error);
}

bool PairingStore::save(std::string* error) {
    // the folders it is in (~/.config) need only exist, made when missing: they may be links or group-writable
    const size_t slash = dir_.rfind('/');
    if (slash != std::string::npos && slash > 0) {
        std::error_code ec;
        std::filesystem::create_directories(dir_.substr(0, slash), ec);
        if (ec) {
            *error = dir_.substr(0, slash) + ": " + ec.message();
            return false;
        }
    }
    if (!own_dir(dir_, true, error)) return false;
    std::string text;
    if (id_) text += "id " + remote_pad::hex(*id_) + "\n";
    for (const auto& t : tokens_) text += "token " + t.first + " " + remote_pad::hex(t.second) + "\n";
    std::string tmp = dir_ + "/.pairing.XXXXXX";
    const int fd = mkstemp(tmp.data());  // O_EXCL, mode 0600
    if (fd < 0) { *error = err(dir_, errno); return false; }
    bool ok = fchmod(fd, 0600) == 0;
    size_t put = 0;
    while (ok && put < text.size()) {
        const ssize_t n = write(fd, text.data() + put, text.size() - put);
        ok = n > 0;
        if (ok) put += size_t(n);
    }
    ok = ok && fsync(fd) == 0;
    const int e = errno;
    ok = close(fd) == 0 && ok;
    if (ok && rename(tmp.c_str(), path().c_str()) == 0) return true;
    *error = err(path(), ok ? errno : e);
    unlink(tmp.c_str());  // the old file stays as it was
    return false;
}

}  // namespace gamepad
