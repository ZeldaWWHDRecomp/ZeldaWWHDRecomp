// SPDX-License-Identifier: MPL-2.0
// nn::olv (Miiverse) over a Tingle Bottle server the player joined (mods/bottles.h). Without one, Miiverse is
// unavailable as before: nn::ac does not connect and nn::olv does not initialize.
// The layout of nn::olv::DownloadedPostData (0xC208 bytes) follows Cemu (MPL-2.0),
// src/Cafe/OS/libs/nn_olv/nn_olv_PostTypes.h; only the fields the game reads are filled.
#include <atomic>
#include <cstring>
#include <mutex>

#include "../bottles/answer.h"
#include "../hle/os_time.h"
#include "../input.h"
#include "../mods/bottles.h"
#include "../mods/packages.h"
#include "../overlay/text_entry.h"
#include "../runtime.h"

extern "C" void hle_unimplemented(Cpu* c, const char* lib, const char* name);

namespace {
namespace b = ::bottles;
namespace client = mods::bottles;

constexpr uint32_t kResultOk = 0, kResultFail = 0xA0000000;
// DownloadedDataBase / DownloadedPostData
constexpr uint32_t kPostSize = 0xC208, kFlags = 0x0, kUserPid = 0x4, kPostId = 0x8, kPostDate = 0x28, kBody = 0x3C,
                   kBodyLen = 0x23C, kTopic = 0xA244, kAppDataLen = 0xA774, kImageSize = 0xA97C, kNickname = 0xAAE0,
                   kEmpathy = 0xC00C, kTopicDataSize = 0x1000;
constexpr uint32_t kHasText = 0x01, kHasImage = 0x04, kHasAppData = 0x40;

// the post the game hands to Miiverse, and the answer the "post app" gives back
struct Upload {
    std::mutex mu;
    uint32_t image = 0, image_size = 0;  // guest
    std::u16string topic;
    b::Post post;
    enum { kIdle, kWriting, kSending, kDone } state = kIdle;
    bool ok = false;
    uint32_t callback = 0, callback_param = 0;  // ProcUI "acquired foreground", which the game registered
} U;
bool g_initialized;
std::atomic<bool> g_unanswered{false};  // the letter prompt went away without an answer

std::u16string read_u16(uint32_t a, int max) {
    std::u16string s;
    for (int i = 0; a && i < max; i++) {
        const uint16_t ch = ld16(a + 2 * i);
        if (!ch) break;
        s.push_back(ch);
    }
    return s;
}
void write_u16(uint32_t a, const std::u16string& s, size_t cap) {
    const size_t n = std::min(s.size(), cap - 1);
    for (size_t i = 0; i < n; i++) st16(a + 2 * (uint32_t)i, s[i]);
    st16(a + 2 * (uint32_t)n, 0);
}
std::string id_at(uint32_t post) {
    std::string id;
    for (uint32_t i = 0; i < b::kIdChars; i++) {
        const char ch = (char)ld8(post + kPostId + i);
        if (!ch) break;
        id += ch;
    }
    return id;
}

void fill(uint32_t at, const b::Post& p) {
    std::memset(mem::ptr(at), 0, kPostSize);
    st32(at + kFlags, (p.text.empty() ? 0 : kHasText) | (p.image.empty() ? 0 : kHasImage | kHasAppData));
    st32(at + kUserPid, p.author);
    for (size_t i = 0; i < p.id.size() && i < b::kIdChars; i++) st8(at + kPostId + (uint32_t)i, (uint8_t)p.id[i]);
    const uint64_t ticks = (uint64_t)os_time::from_unix((int64_t)p.date);
    st32(at + kPostDate, (uint32_t)(ticks >> 32));
    st32(at + kPostDate + 4, (uint32_t)ticks);
    const std::u16string text = b::to_u16(p.text);
    write_u16(at + kBody, text, 256);
    st32(at + kBodyLen, (uint32_t)text.size());
    write_u16(at + kTopic, b::to_u16(p.topic), 152);
    write_u16(at + kNickname, b::to_u16(p.name), 16);
    // the picture's app data (what the pictograph shows, for the game's figurine quest) is never passed on:
    // it stays zero, so a received picture counts as nothing
    st32(at + kAppDataLen, p.image.empty() ? 0 : 16);
    st32(at + kImageSize, (uint32_t)p.image.size());
    st32(at + kEmpathy, p.yeahs);
}

void finish(bool ok) {
    std::lock_guard<std::mutex> lk(U.mu);
    U.state = Upload::kDone;
    U.ok = ok;
}

// the text typed (or not): send the bottle, or tell the game the post app was closed
void written(bool ok, const std::u16string& text) {
    b::Post p;
    {
        std::lock_guard<std::mutex> lk(U.mu);
        if (U.state != Upload::kWriting) return;  // one letter, one send: a second answer is ignored
        U.post.text = b::clean_text(b::to_utf8(text), b::kTextChars);
        p = U.post;
        ok = ok && !(p.text.empty() && p.image.empty());
        if (ok) U.state = Upload::kSending;
    }
    if (ok) client::send(std::move(p));
    else finish(false);
}

void compose() {
    const auto st = client::status();
#if WWHD_BOTTLES_TEST_ENV  // never in a player's build: it sends without the player typing
    if (const char* t = getenv("WWHD_BOTTLES_TEXT")) {  // tests
        std::u16string s;
        for (const char* p = t; *p; p++) s.push_back((unsigned char)*p);
        return written(true, s);
    }
#endif
    std::u16string hint = b::to_u16("To " + st.server + ", run independently: it sees your text, picture and IP");
    // a prompt replaced or closed without an answer must end the letter too (ProcUIProcessMessages)
    g_unanswered = false;
    auto done = b::answer_or_abandon([](bool ok, std::u16string text) { written(ok, text); }, g_unanswered);
    text_entry::Request r;
    r.hint = hint;
    r.max_len = b::kTextChars;
    if (!text_entry::start(r, done)) input::prompt_text(r.initial, r.max_len, done);
}
}  // namespace

// ---- connection: the game's Miiverse thread connects, then initializes
HLE(nn_ac, Connect__Q2_2nn2acFv) { ret(c, client::active() ? kResultOk : kResultFail); }
HLE(nn_olv, Initialize__Q2_2nn3olvFPCQ3_2nn3olv15InitializeParam) {
    g_initialized = client::active();
    if (g_initialized) LOG("[bottles] the game's Miiverse starts");
    ret(c, g_initialized ? kResultOk : kResultFail);
}
HLE(nn_olv, IsInitialized__Q2_2nn3olvFv) { ret(c, g_initialized); }
HLE(nn_olv, Finalize__Q2_2nn3olvFv) { g_initialized = false; ret(c, kResultOk); }
HLE(nn_olv, Cancel__Q2_2nn3olvFv) { ret(c, kResultOk); }
HLE(nn_olv, GetErrorCode__Q2_2nn3olvFRCQ2_2nn6Result) { ret(c, 0); }

// ---- received posts
HLE(nn_olv, DownloadPostDataList__Q2_2nn3olvFPQ3_2nn3olv19DownloadedTopicDataPQ3_2nn3olv18DownloadedPostDataPUiUiPCQ3_2nn3olv25DownloadPostDataListParam) {
    const uint32_t topic = arg(c, 0), posts = arg(c, 1), count = arg(c, 2), max = arg(c, 3);
    if (!client::active() || !posts || !count) return ret(c, kResultFail);
    client::game_downloads_here();
    const auto list = client::received();
    const uint32_t n = (uint32_t)std::min<size_t>({list.size(), max, b::kListMax});
    if (topic) std::memset(mem::ptr(topic), 0, kTopicDataSize);
    for (uint32_t i = 0; i < n; i++) fill(posts + i * kPostSize, list[i]);
    st32(count, n);
    LOG("[bottles] the game takes %u bottle(s)", n);
    ret(c, kResultOk);
}
HLE(nn_olv, TestFlags__Q3_2nn3olv18DownloadedDataBaseCFUi) { ret(c, (ld32(arg(c, 0) + kFlags) & arg(c, 1)) ? 1 : 0); }
HLE(nn_olv, GetUserPid__Q3_2nn3olv18DownloadedDataBaseCFv) { ret(c, ld32(arg(c, 0) + kUserPid)); }
HLE(nn_olv, GetPostId__Q3_2nn3olv18DownloadedDataBaseCFv) { ret(c, arg(c, 0) + kPostId); }
HLE(nn_olv, GetPostDate__Q3_2nn3olv18DownloadedDataBaseCFv) {
    ret64(c, (uint64_t)ld32(arg(c, 0) + kPostDate) << 32 | ld32(arg(c, 0) + kPostDate + 4));
}
HLE(nn_olv, GetMiiNickname__Q3_2nn3olv18DownloadedDataBaseCFv) { ret(c, arg(c, 0) + kNickname); }
HLE(nn_olv, GetTopicTag__Q3_2nn3olv18DownloadedDataBaseCFv) { ret(c, arg(c, 0) + kTopic); }
HLE(nn_olv, GetBodyText__Q3_2nn3olv18DownloadedDataBaseCFPwUi) {
    const uint32_t post = arg(c, 0), out = arg(c, 1), max = arg(c, 2);
    if (!out || !max || !(ld32(post + kFlags) & kHasText)) return ret(c, kResultFail);
    write_u16(out, read_u16(post + kBody, 255), max);
    ret(c, kResultOk);
}
HLE(nn_olv, GetBodyMemo__Q3_2nn3olv18DownloadedDataBaseCFPUcPUiUi) { ret(c, kResultFail); }  // no handwriting
HLE(nn_olv, GetAppData__Q3_2nn3olv18DownloadedDataBaseCFPUcPUiUi) {
    const uint32_t post = arg(c, 0), out = arg(c, 1), size = arg(c, 2), max = arg(c, 3);
    if (!out || !(ld32(post + kFlags) & kHasAppData)) return ret(c, kResultFail);
    const uint32_t n = std::min(max, ld32(post + kAppDataLen));
    std::memset(mem::ptr(out), 0, n);
    if (size) st32(size, n);
    ret(c, kResultOk);
}
HLE(nn_olv, GetExternalImageDataSize__Q3_2nn3olv18DownloadedDataBaseCFv) { ret(c, ld32(arg(c, 0) + kImageSize)); }
HLE(nn_olv, DownloadExternalImageData__Q3_2nn3olv18DownloadedDataBaseCFPvPUiUi) {
    const uint32_t post = arg(c, 0), out = arg(c, 1), size = arg(c, 2), max = arg(c, 3);
    b::Bytes image;
    if (!out || !client::image_of(id_at(post), image) || image.size() > max) return ret(c, kResultFail);
    std::memset(mem::ptr(out), 0, max);
    std::memcpy(mem::ptr(out), image.data(), image.size());
    if (size) st32(size, (uint32_t)image.size());
    ret(c, kResultOk);
}
HLE(nn_olv, GetEmpathyCount__Q3_2nn3olv18DownloadedPostDataCFv) { ret(c, ld32(arg(c, 0) + kEmpathy)); }
HLE(nn_olv, GetCommentCount__Q3_2nn3olv18DownloadedPostDataCFv) { ret(c, 0); }

// ---- sending: the original starts the system's post app; here a text prompt over the game
HLE(nn_olv, SetExternalImageData__Q3_2nn3olv15UploadParamBaseFPCUcUi) {
    std::lock_guard<std::mutex> lk(U.mu);
    U.image = arg(c, 1), U.image_size = arg(c, 2);
    ret(c, kResultOk);
}
HLE(nn_olv, SetTopicTag__Q3_2nn3olv15UploadParamBaseFPCw) {
    std::lock_guard<std::mutex> lk(U.mu);
    U.topic = read_u16(arg(c, 1), b::kTopicChars);
    ret(c, kResultOk);
}
HLE(nn_olv, SetAppData__Q3_2nn3olv15UploadParamBaseFPCUcUi) { ret(c, kResultOk); }
HLE(nn_olv, SetSearchKey__Q3_2nn3olv15UploadParamBaseFPCwUc) { ret(c, kResultOk); }
HLE(nn_olv, SetBodyTextMaxLength__Q3_2nn3olv28UploadPostDataByPostAppParamFUi) { ret(c, kResultOk); }
HLE(nn_olv, SetFlags__Q3_2nn3olv28UploadPostDataByPostAppParamFUi) { ret(c, kResultOk); }
HLE(nn_olv, UploadPostDataByPostApp__Q2_2nn3olvFPCQ3_2nn3olv28UploadPostDataByPostAppParam) {
    if (!client::active()) return ret(c, kResultFail);
    {
        std::lock_guard<std::mutex> lk(U.mu);
        if (U.state != Upload::kIdle) return ret(c, kResultFail);
        U.post = {};
        U.post.topic = b::clean_text(b::to_utf8(U.topic), b::kTopicChars);
        const uint32_t n = std::min<uint32_t>(U.image_size, b::kImageInMax);
        if (U.image && n) U.post.image.assign(mem::ptr(U.image), mem::ptr(U.image) + n);
        LOG("[bottles] a letter to write (picture buffer %u bytes)", n);
        U.image = U.image_size = 0;
        U.state = Upload::kWriting;
    }
    compose();
    ret(c, kResultOk);
}
HLE(nn_olv, GetResultByPostApp__Q2_2nn3olvFv) {
    std::lock_guard<std::mutex> lk(U.mu);
    ret(c, U.ok ? kResultOk : kResultFail);
}
HLE(proc_ui, ProcUIRegisterCallback) {
    if (arg(c, 0) == 0) U.callback = arg(c, 1), U.callback_param = arg(c, 2);  // PROCUI_CALLBACK_ACQUIRE
}
// the post app "returns": the game's callback runs on its main thread, as when the console came back to it
HLE(proc_ui, ProcUIProcessMessages) {
    bool sent = false;
    if (client::take_sent(sent)) finish(sent);
    if (g_unanswered.exchange(false)) written(false, {});
    uint32_t callback = 0, param = 0;
    {
        std::lock_guard<std::mutex> lk(U.mu);
        if (U.state == Upload::kDone) U.state = Upload::kIdle, callback = U.callback, param = U.callback_param;
    }
    if (callback) {
        Cpu call = *c;
        guest_call(&call, callback, {param});
    }
    ret(c, 0);  // PROCUI_STATUS_IN_FOREGROUND
}

// ---- Yeah, and "open in Miiverse" (the game's way to see a post's page: here, where to report it)
namespace {
std::mutex g_id_mu;
std::string g_yeah_id;
std::string read_id(uint32_t a) {
    std::string s;
    for (uint32_t i = 0; a && i < b::kIdChars; i++) {
        const char ch = (char)ld8(a + i);
        if (!ch) break;
        s += ch;
    }
    return s;
}
}  // namespace
HLE(nn_olv, SetPostId__Q3_2nn3olv28UploadEmpathyToPostDataParamFPCc) {
    std::lock_guard<std::mutex> lk(g_id_mu);
    g_yeah_id = read_id(arg(c, 1));
    ret(c, kResultOk);
}
HLE(nn_olv, UploadEmpathyToPostData__Q2_2nn3olvFPCQ3_2nn3olv28UploadEmpathyToPostDataParam) {
    std::lock_guard<std::mutex> lk(g_id_mu);
    if (!client::active() || !b::valid_id(g_yeah_id)) return ret(c, kResultFail);
    client::yeah(g_yeah_id);
    ret(c, kResultOk);
}
HLE(nn_olv, StartPortalApp__Q2_2nn3olvFPCQ3_2nn3olv19StartPortalAppParam) {
    if (!client::active()) return ret(c, kResultFail);
    mods::packages::post_toast("There is no Miiverse page. To report or hide a sender: Settings (Esc) > Bottles.");
    ret(c, kResultOk);
}
