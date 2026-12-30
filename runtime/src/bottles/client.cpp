// SPDX-License-Identifier: MPL-2.0
#include "client.h"

#include <cstring>

namespace bottles {
using online::proto::Reader;
using online::proto::Writer;
namespace crypto = online::proto::crypto;

bool decode_info(Reader& r, ServerInfo& o) {
    o.name = read_str16(r, 48 * 3);
    o.contact = read_str16(r, 96 * 3);
    o.rules = read_str16(r, 600 * 3);
    const uint8_t f = r.u8();
    o.open = f & 1;
    o.approval = f & 2;
    return r.done() && valid_text(o.name, 48) && valid_text(o.contact, 96) && valid_text(o.rules, 600);
}

bool Session::open(const std::string& address, uint8_t pinned[32], std::string& why) {
    std::string host;
    uint16_t port;
    if (!parse_address(address, host, port)) {
        why = "that is not a server address (name or name:port)";
        return false;
    }
    link_.deadline(20);
    if (!link_.connect(host, port, why)) return false;
    uint8_t key[32];
    if (!link_.handshake_client(key, why)) return false;
    static const uint8_t none[32] = {};
    if (std::memcmp(pinned, none, 32) != 0 && std::memcmp(pinned, key, 32) != 0) {
        why = "the server's key has changed; it may not be the server you joined";
        refused_ = true;
        return false;
    }
    std::memcpy(pinned, key, 32);
    return true;
}

bool Session::ask(const Bytes& request, Bytes& reply, std::string& why) {
    Bytes in;
    refused_ = false;
    link_.deadline(30);
    if (!link_.send(request) || !link_.recv(in, kMessageMax) || in.empty()) {
        why = "the connection to the server broke";
        return false;
    }
    if (in[0] != 0) {
        Reader r(in.data() + 1, in.size() - 1);
        const std::string e = read_str16(r, 600);
        why = r.ok() && valid_text(e, 200) && !e.empty() ? e : "the server refused";
        refused_ = why != "too many requests";
        return false;
    }
    reply.assign(in.begin() + 1, in.end());
    return true;
}

bool Session::info(ServerInfo& out, std::string& why) {
    Bytes reply;
    if (!ask({(uint8_t)Msg::kInfo}, reply, why)) return false;
    Reader r(reply);
    if (decode_info(r, out)) return true;
    why = "the server's answer can't be read";
    return false;
}

bool Session::auth(const crypto::Identity& me, const std::string& secret, std::string& why) {
    Bytes q = {(uint8_t)Msg::kAuth}, reply;
    Writer w(q);
    w.bytes(me.pub, 32);
    uint8_t sig[crypto::kSigBytes];
    const Bytes m = link_.auth_bytes();
    crypto::sign(me, m.data(), m.size(), sig);
    w.bytes(sig, sizeof sig);
    str16(w, secret);
    return ask(q, reply, why);
}

bool Session::list(std::vector<ListEntry>& out, std::string& why) {
    Bytes reply;
    if (!ask({(uint8_t)Msg::kList}, reply, why)) return false;
    Reader r(reply);
    if (decode_list(r, out) && r.done()) return true;
    why = "the server's answer can't be read";
    return false;
}

bool Session::get(const std::string& id, Post& out, std::string& why) {
    Bytes q = {(uint8_t)Msg::kGet}, reply;
    Writer w(q);
    str16(w, id);
    if (!ask(q, reply, why)) return false;
    Reader r(reply);
    Bytes clean;
    if (!decode_post(r, out) || !r.done() || out.id != id ||
        (!out.image.empty() && !sanitize_jpeg(out.image.data(), out.image.size(), clean))) {
        why = "the server sent a bottle that can't be read";
        return false;
    }
    out.image.swap(clean);
    return true;
}

bool Session::put(const Post& p, std::string& id, std::string& why) {
    Bytes q = {(uint8_t)Msg::kPut}, reply;
    encode_submission(p, q);
    if (!ask(q, reply, why)) return false;
    Reader r(reply);
    id = read_str16(r, kIdChars);
    return true;
}

bool Session::yeah(const std::string& id, std::string& why) {
    Bytes q = {(uint8_t)Msg::kYeah}, reply;
    Writer w(q);
    str16(w, id);
    return ask(q, reply, why);
}

bool Session::report(const std::string& id, const std::string& reason, std::string& why) {
    Bytes q = {(uint8_t)Msg::kReport}, reply;
    Writer w(q);
    str16(w, id);
    str16(w, reason);
    return ask(q, reply, why);
}

}  // namespace bottles
