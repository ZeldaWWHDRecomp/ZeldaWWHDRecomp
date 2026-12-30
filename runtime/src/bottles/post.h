// SPDX-License-Identifier: MPL-2.0
// Tingle Bottles through a self-hosted server (docs/tingle-bottles.md): what a bottle holds, the limits both the
// server and the game enforce, and the wire form. No game, UI or socket code here.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "../online/proto/wire.h"

namespace bottles {

using Bytes = online::proto::Bytes;

constexpr int kNameChars = 10;    // the game keeps 10 characters of a sender's name
constexpr int kTextChars = 100;   // the game's body buffer holds 100 characters and the end
constexpr int kTopicChars = 50;   // the location line
constexpr int kReasonChars = 200;
constexpr size_t kIdChars = 22;
constexpr size_t kImageInMax = 0x50000;   // the game's pictograph slot
constexpr size_t kImageMax = 0x40000;     // a re-encoded picture on the wire and on disk
constexpr int kImageWidthMax = 800, kImageHeightMax = 450;  // HD's pictograph: a larger one may not fit the game
constexpr size_t kListMax = 50;           // the game asks for up to 50 posts
constexpr size_t kMessageMax = kImageMax + 4096;  // the largest message of a joined connection

struct Post {
    std::string id;     // assigned by the server
    std::string name, text, topic;  // UTF-8
    Bytes image;        // JPEG, or empty (text only)
    uint64_t date = 0;  // seconds since 1970
    uint32_t author = 0;  // a number made from the sender's key (never 0 in a listed post)
    uint32_t yeahs = 0;
};

struct ListEntry {
    std::string id;
    uint32_t author = 0, yeahs = 0;
};

// valid UTF-8 in the basic plane, at most `max_chars` characters, no control or text-direction characters
bool valid_text(const std::string& s, int max_chars);
bool valid_id(const std::string& s);  // 1..22 of 0-9 a-f
// UTF-8 to UTF-16 (of valid text) and back; what can't be shown is left out
std::u16string to_u16(const std::string& s);
std::string to_utf8(const std::u16string& s);
// at most `max_chars` characters of text that valid_text accepts
std::string clean_text(const std::string& s, int max_chars);

// Decodes a single-scan baseline JPEG (at most kImageInMax bytes and kImageWidthMax x kImageHeightMax) and encodes it again, so only
// pixels pass: no metadata, no unusual coding. False for anything else.
bool sanitize_jpeg(const uint8_t* d, size_t n, Bytes& out);

// name, text, topic, image: what a player sends
void encode_submission(const Post& p, Bytes& out);
bool decode_submission(online::proto::Reader& r, Post& p);
// a submission plus id, date, author, yeahs: what a player receives
void encode_post(const Post& p, Bytes& out);
bool decode_post(online::proto::Reader& r, Post& p);
// the same without the picture: `r` may end right after the picture's length, which goes to `image_size`
bool decode_post_head(online::proto::Reader& r, Post& p, uint32_t& image_size);
void encode_list(const std::vector<ListEntry>& l, Bytes& out);
bool decode_list(online::proto::Reader& r, std::vector<ListEntry>& l);

// u16 length + bytes, at most `cap`
void str16(online::proto::Writer& w, const std::string& s);
std::string read_str16(online::proto::Reader& r, size_t cap);

std::string to_hex(const uint8_t* d, size_t n);
bool from_hex(const std::string& hex, uint8_t* out, size_t n);
uint32_t author_of(const uint8_t key[32]);

}  // namespace bottles
