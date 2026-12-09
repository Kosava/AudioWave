// cpp/metadata/tag_reader.cpp
// TagLib-based tag reader. Uses only API shared by TagLib 1.12+ and 2.x.
#ifdef _WIN32
#include <windows.h>
#endif
#include <cstdlib>
#include <mutex>

#include <audioproperties.h>
#include <fileref.h>
#include <tag.h>
#include <tdebuglistener.h>
#include <tpropertymap.h>

#include "metadata.h"

namespace aw {

namespace {

// TagLib otherwise prints parser warnings for slightly broken files to stderr.
class SilentListener final : public TagLib::DebugListener {
public:
    void printMessage(const TagLib::String&) override {}
};

void silence_taglib() {
    static std::once_flag once;
    static SilentListener listener;
    std::call_once(once, [] {
        const char* env = std::getenv("AUDIOWAVE_TAGLIB_LOG");
        if (!(env && *env && std::string(env) != "0")) TagLib::setDebugListener(&listener);
    });
}

std::string utf8(const TagLib::String& s) {
    return s.isEmpty() ? std::string() : s.to8Bit(true);
}

std::string first_property(const TagLib::PropertyMap& map, const char* key) {
    const auto it = map.find(key);
    if (it == map.end() || it->second.isEmpty()) return {};
    return utf8(it->second.front());
}

// "3/12" → 3; anything unparsable → 0.
int leading_number(const std::string& text) {
    int value = 0;
    bool any = false;
    for (char c : text) {
        if (c >= '0' && c <= '9') {
            value = value * 10 + (c - '0');
            any = true;
            if (value > 100000) return 0;
        } else if (any) {
            break;
        } else if (c != ' ') {
            return 0;
        }
    }
    return any ? value : 0;
}

}  // namespace

#ifdef _WIN32
// TagLib na Windows-u uskom stringu daje „ANSI“ kodnu stranu; UTF-8 putanja se pretvara u UTF-16.
std::wstring widen(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
    return out;
}
#endif

TagInfo read_tags(const std::string& path) {
    silence_taglib();
    TagInfo info;
    info.path = path;
    try {
#ifdef _WIN32
        const std::wstring wide = widen(path);
        TagLib::FileRef ref(wide.c_str(), true, TagLib::AudioProperties::Average);
#else
        TagLib::FileRef ref(path.c_str(), true, TagLib::AudioProperties::Average);
#endif
        if (ref.isNull()) {
            info.error = "unsupported or unreadable file";
            return info;
        }
        if (const TagLib::Tag* tag = ref.tag()) {
            info.title = utf8(tag->title());
            info.artist = utf8(tag->artist());
            info.album = utf8(tag->album());
            info.genre = utf8(tag->genre());
            info.year = static_cast<int>(tag->year());
            info.track_no = static_cast<int>(tag->track());
        }
        if (ref.file() != nullptr) {
            const TagLib::PropertyMap props = ref.file()->properties();
            info.album_artist = first_property(props, "ALBUMARTIST");
            info.disc_no = leading_number(first_property(props, "DISCNUMBER"));
            if (info.track_no == 0) info.track_no = leading_number(first_property(props, "TRACKNUMBER"));
            if (info.year == 0) info.year = leading_number(first_property(props, "DATE"));
        }
        if (const TagLib::AudioProperties* audio = ref.audioProperties()) {
            const int length = audio->lengthInMilliseconds();
            info.duration_ms = length > 0 ? length : -1;
            info.bitrate = audio->bitrate();
            info.sample_rate = audio->sampleRate();
            info.channels = audio->channels();
        }
        info.ok = true;
    } catch (const std::exception& exc) {
        info.ok = false;
        info.error = exc.what();
    } catch (...) {
        info.ok = false;
        info.error = "unknown error";
    }
    return info;
}

std::vector<TagInfo> read_tags_batch(const std::vector<std::string>& paths) {
    std::vector<TagInfo> out;
    out.reserve(paths.size());
    for (const auto& path : paths) out.push_back(read_tags(path));
    return out;
}

}  // namespace aw
