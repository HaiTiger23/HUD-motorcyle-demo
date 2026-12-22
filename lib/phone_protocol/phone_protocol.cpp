#include "phone_protocol.h"

#include <stdio.h>
#include <string.h>

namespace phone {
namespace {
// Trim a trailing partial UTF-8 codepoint after a bounded copy.
void trimUtf8(char* text, size_t capacity) {
    const size_t size = strlen(text);
    if (!size) return;
    size_t lead = size - 1;
    while (lead > 0 && (static_cast<uint8_t>(text[lead]) & 0xC0) == 0x80) --lead;
    const uint8_t byte = static_cast<uint8_t>(text[lead]);
    const size_t expected = byte < 0x80 ? 1 : byte < 0xE0 ? 2 : byte < 0xF0 ? 3 : 4;
    if (lead + expected > size) text[lead] = '\0';
    text[capacity - 1] = '\0';
}

bool leap(int year) {
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}
}

void AncsParser::begin(uint32_t uid, uint8_t category, bool metadata) {
    *this = AncsParser{};
    notice_.uid = uid;
    notice_.category = category;
    metadata_ = metadata;
}

void AncsParser::finishAttribute() {
    if (attribute_ == 0) received_ |= 1;
    if (attribute_ == 1) received_ |= 2;
    if (attribute_ == 3) received_ |= 4;
    if (attribute_ == 5) received_ |= 8;
    if (attribute_ == 7) received_ |= 16;
    tupleSize_ = 0;
    consumed_ = 0;
    if (received_ == (metadata_ ? 31 : 7)) {
        trimUtf8(notice_.app, sizeof(notice_.app));
        trimUtf8(notice_.title, sizeof(notice_.title));
        trimUtf8(notice_.message, sizeof(notice_.message));
        trimUtf8(notice_.negativeAction, sizeof(notice_.negativeAction));
        complete_ = true;
    }
}

bool AncsParser::feed(const uint8_t* bytes, size_t size) {
    if (failed_ || complete_) return complete_;
    for (size_t i = 0; i < size && !complete_; ++i) {
        if (headerSize_ < sizeof(header_)) {
            header_[headerSize_++] = bytes[i];
            if (headerSize_ == sizeof(header_)) {
                const uint32_t uid = static_cast<uint32_t>(header_[1]) |
                    (static_cast<uint32_t>(header_[2]) << 8) |
                    (static_cast<uint32_t>(header_[3]) << 16) |
                    (static_cast<uint32_t>(header_[4]) << 24);
                if (header_[0] != 0 || uid != notice_.uid) {
                    failed_ = true;
                    return false;
                }
            }
            continue;
        }
        if (tupleSize_ < sizeof(tuple_)) {
            tuple_[tupleSize_++] = bytes[i];
            if (tupleSize_ == sizeof(tuple_)) {
                attribute_ = tuple_[0];
                length_ = tuple_[1] | (static_cast<uint16_t>(tuple_[2]) << 8);
                consumed_ = 0;
                if (length_ > 4096 || (attribute_ != 0 && attribute_ != 1 && attribute_ != 3 &&
                                      !(metadata_ && (attribute_ == 5 || attribute_ == 7)))) {
                    failed_ = true;
                    return false;
                }
                if (!length_) finishAttribute();
            }
            continue;
        }
        char* destination = attribute_ == 0 ? notice_.app : attribute_ == 1 ? notice_.title :
                            attribute_ == 3 ? notice_.message : attribute_ == 5 ? notice_.date : notice_.negativeAction;
        const size_t capacity = attribute_ == 0 ? sizeof(notice_.app) :
                                attribute_ == 1 ? sizeof(notice_.title) : attribute_ == 3 ? sizeof(notice_.message) :
                                attribute_ == 5 ? sizeof(notice_.date) : sizeof(notice_.negativeAction);
        if (consumed_ < capacity - 1) destination[consumed_] = static_cast<char>(bytes[i]);
        if (++consumed_ == length_) finishAttribute();
    }
    return complete_;
}

void AppNameParser::begin(const char* identifier) {
    *this=AppNameParser{};
    const size_t length=strlen(identifier);
    if(!length || length>=sizeof(expected_)) { failed_=true; return; }
    memcpy(expected_,identifier,length+1);
}

bool AppNameParser::feed(const uint8_t* bytes,size_t size) {
    if(failed_ || complete_) return complete_;
    for(size_t i=0;i<size;++i) {
        const uint8_t value=bytes[i];
        if(stage_==0) { if(value!=1) { failed_=true; return false; } stage_=1; }
        else if(stage_==1) {
            if(!value) {
                if(strcmp(expected_,echoed_)) { failed_=true; return false; }
                stage_=2;
            } else {
                if(position_>=sizeof(echoed_)-1) { failed_=true; return false; }
                echoed_[position_++]=char(value);
            }
        } else if(stage_==2) {
            if(value!=0) { failed_=true; return false; } stage_=3;
        } else if(stage_==3) { length_=value; stage_=4; }
        else if(stage_==4) {
            length_|=uint16_t(value)<<8;
            if(length_>4096) { failed_=true; return false; }
            stage_=5;
            if(!length_) { complete_=true; return true; }
        } else {
            if(consumed_<sizeof(name_)-1) name_[consumed_]=char(value);
            if(++consumed_==length_) { trimUtf8(name_,sizeof(name_)); complete_=true; return true; }
        }
    }
    return false;
}


bool decodeLocalTime(const uint8_t* data, size_t size, int32_t& offsetSeconds) {
    if (size < 2) return false;
    const int zone = static_cast<int8_t>(data[0]);
    const int dst = data[1];
    if (zone < -48 || zone > 56 || (dst != 0 && dst != 2 && dst != 4 && dst != 8)) return false;
    offsetSeconds = (zone + dst) * 15 * 60;
    return true;
}

bool decodeCurrentTime(const uint8_t* data, size_t size, int32_t offsetSeconds,
                       ClockSample& sample) {
    if (size < 10) return false;
    const int year = data[0] | (static_cast<int>(data[1]) << 8);
    const int month = data[2];
    const int day = data[3];
    static const int monthDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (year < 2020 || year > 2099 || month < 1 || month > 12 || day < 1 ||
        day > monthDays[month - 1] + (month == 2 && leap(year) ? 1 : 0) ||
        data[4] > 23 || data[5] > 59 || data[6] > 59 ||
        offsetSeconds < -12 * 3600 || offsetSeconds > 16 * 3600) return false;
    int64_t days = 0;
    for (int y = 1970; y < year; ++y) days += leap(y) ? 366 : 365;
    for (int m = 1; m < month; ++m) days += monthDays[m - 1] + (m == 2 && leap(year) ? 1 : 0);
    days += day - 1;
    sample.utcSeconds = days * 86400 + data[4] * 3600 + data[5] * 60 + data[6] - offsetSeconds;
    sample.utcOffsetSeconds = offsetSeconds;
    return true;
}

bool isGoogleMaps(const char* id) {
    return strcmp(id, "com.google.Maps") == 0 || strcmp(id, "com.google.maps") == 0;
}

static bool containsInsensitive(const char* haystack, const char* needle) {
    if (!haystack || !needle || !needle[0]) return false;
    const size_t nlen = strlen(needle);
    for (const char* p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i]) {
            unsigned char a = static_cast<unsigned char>(p[i]);
            unsigned char b = static_cast<unsigned char>(needle[i]);
            if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a + 32);
            if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b + 32);
            if (a != b) break;
            ++i;
        }
        if (i == nlen) return true;
    }
    return false;
}


static bool isCallApp(const char* id) {
    if (!id) return false;
    static const char* const apps[] = {
        "com.apple.mobilephone",
        "com.apple.facetime",
        "com.vng.zalo",
        "com.facebook.Messenger",
        "ph.telegra.Telegraph",
        "com.viber",
        "net.whatsapp.WhatsApp"
    };
    for (const char* app : apps) {
        if (strcmp(id, app) == 0) return true;
    }
    return false;
}


bool isIncomingCall(const Notice& notice) {
    const bool hasReject =
        containsInsensitive(notice.title, "nhỡ") ||
        containsInsensitive(notice.message, "nhỡ") ||
        containsInsensitive(notice.title, "Nhỡ") ||
        containsInsensitive(notice.message, "Nhỡ") ||
        containsInsensitive(notice.title, "missed") ||
        containsInsensitive(notice.message, "missed") ||
        containsInsensitive(notice.title, "ended") ||
        containsInsensitive(notice.message, "ended") ||
        containsInsensitive(notice.title, "kết thúc") ||
        containsInsensitive(notice.message, "kết thúc") ||
        containsInsensitive(notice.title, "Kết thúc") ||
        containsInsensitive(notice.message, "Kết thúc");
    if (hasReject) return false;
    if (notice.category == 1) return true;
    if (!isCallApp(notice.app)) return false;
    static const char* const callTerms[] = {
        "cuộc gọi", "Cuộc gọi",
        "đang gọi", "Đang gọi",
        "incoming call", "audio call", "video call", "voice call", "calling"
    };
    for (const char* term : callTerms) {
        if (containsInsensitive(notice.title, term) || containsInsensitive(notice.message, term)) return true;
    }
    return false;
}

static bool extractDistance(const char* text, uint32_t& metres, char (&display)[32], bool& wholeTextIsDistance) {
    wholeTextIsDistance = false;
    if (!text || !text[0]) return false;
    for (const char* p = text; *p; ++p) {
        if (*p < '0' || *p > '9') continue;
        // Avoid matching numbers embedded inside words (e.g. "Q10", "QL1A").
        if (p > text) {
            const unsigned char prev = static_cast<unsigned char>(p[-1]);
            if ((prev >= 'a' && prev <= 'z') || (prev >= 'A' && prev <= 'Z') || (prev >= '0' && prev <= '9')) continue;
        }
        const char* start = p;
        double value = 0.0;
        while (*p >= '0' && *p <= '9') {
            value = value * 10.0 + double(*p - '0');
            ++p;
        }
        if ((*p == '.' || *p == ',') && p[1] >= '0' && p[1] <= '9') {
            ++p;
            double frac = 0.1;
            while (*p >= '0' && *p <= '9') {
                value += double(*p - '0') * frac;
                frac *= 0.1;
                ++p;
            }
        }
        const char* numEnd = p;
        while (*p == ' ' || *p == '\t') ++p;
        double factor = 0.0;
        const char* unit = nullptr;
        size_t unitLen = 0;
        auto matchUnit = [&](const char* u, double f) {
            const size_t l = strlen(u);
            for (size_t i = 0; i < l; ++i) {
                unsigned char a = static_cast<unsigned char>(p[i]);
                unsigned char b = static_cast<unsigned char>(u[i]);
                if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a + 32);
                if (a != b) return false;
            }
            const unsigned char next = static_cast<unsigned char>(p[l]);
            if ((next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z') || (next >= '0' && next <= '9')) return false;
            factor = f; unit = u; unitLen = l;
            return true;
        };
        if (matchUnit("km", 1000.0) || matchUnit("mét", 1.0) || matchUnit("m", 1.0) ||
            matchUnit("ft", 0.3048) || matchUnit("mi", 1609.344) || matchUnit("yd", 0.9144)) {
            const double m = value * factor;
            if (m < 0.0 || m > 500000.0) continue;
            metres = static_cast<uint32_t>(m + 0.5);
            // Copy clean display string "<number> <unit>"
            size_t numLen = static_cast<size_t>(numEnd - start);
            if (numLen > 12) numLen = 12;
            const char* prettyUnit = strcmp(unit, "mét") == 0 ? "m" : unit;
            snprintf(display, sizeof(display), "%.*s %s", int(numLen), start, prettyUnit);
            // Check if the whole string was essentially just this distance token
            const char* lead = text;
            while (*lead == ' ' || *lead == '\t' || *lead == '\n' || *lead == '\r') ++lead;
            const char* trail = p + unitLen;
            while (*trail == ' ' || *trail == '\t' || *trail == '\n' || *trail == '\r' || *trail == '.' || *trail == '-') ++trail;
            wholeTextIsDistance = (lead == start && *trail == 0);
            return true;
        }
    }
    return false;
}

static bool hasAnyTerm(const char* a, const char* b, const char* const* terms, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (containsInsensitive(a, terms[i]) || containsInsensitive(b, terms[i])) return true;
    }
    return false;
}

static bool classifyNavManeuver(const char* a, const char* b, uint8_t& out) {
    static const char* const leftTerms[] = {"trái", "Trái", "left"};
    static const char* const rightTerms[] = {"phải", "Phải", "right"};
    const bool left = hasAnyTerm(a, b, leftTerms, 3);
    const bool right = hasAnyTerm(a, b, rightTerms, 3);

    static const char* const arriveTerms[] = {"đến nơi", "Đến nơi", "đích", "Đích", "arrived", "destination"};
    if (hasAnyTerm(a, b, arriveTerms, 6)) { out = 6; return true; }

    static const char* const uTurnTerms[] = {"quay đầu", "Quay đầu", "u-turn", "u turn"};
    if (hasAnyTerm(a, b, uTurnTerms, 4)) { out = 5; return true; }

    static const char* const roundTerms[] = {"vòng xuyến", "Vòng xuyến", "bùng binh", "Bùng binh", "roundabout", "rotary"};
    if (hasAnyTerm(a, b, roundTerms, 6)) {
        out = left ? 15 : right ? 16 : 14;
        return true;
    }

    static const char* const sharpLeft[] = {"rẽ gắt trái", "ngoặt trái", "sharp left"};
    if (hasAnyTerm(a, b, sharpLeft, 3)) { out = 7; return true; }
    static const char* const sharpRight[] = {"rẽ gắt phải", "ngoặt phải", "sharp right"};
    if (hasAnyTerm(a, b, sharpRight, 3)) { out = 8; return true; }

    static const char* const slightLeft[] = {"chếch trái", "slight left"};
    if (hasAnyTerm(a, b, slightLeft, 2)) { out = 3; return true; }
    static const char* const slightRight[] = {"chếch phải", "slight right"};
    if (hasAnyTerm(a, b, slightRight, 2)) { out = 4; return true; }

    static const char* const exitTerms[] = {"ra nhánh", "lối ra", "exit", "ramp"};
    if (hasAnyTerm(a, b, exitTerms, 4) && (left || right)) { out = left ? 12 : 13; return true; }

    static const char* const mergeTerms[] = {"nhập làn", "merge"};
    if (hasAnyTerm(a, b, mergeTerms, 2)) { out = 11; return true; }

    static const char* const keepLeft[] = {"giữ bên trái", "đi bên trái", "keep left"};
    if (hasAnyTerm(a, b, keepLeft, 3)) { out = 9; return true; }
    static const char* const keepRight[] = {"giữ bên phải", "đi bên phải", "keep right"};
    if (hasAnyTerm(a, b, keepRight, 3)) { out = 10; return true; }

    static const char* const turnLeft[] = {"rẽ trái", "Rẽ trái", "quẹo trái", "Quẹo trái", "turn left"};
    if (hasAnyTerm(a, b, turnLeft, 5)) { out = 1; return true; }
    static const char* const turnRight[] = {"rẽ phải", "Rẽ phải", "quẹo phải", "Quẹo phải", "turn right"};
    if (hasAnyTerm(a, b, turnRight, 5)) { out = 2; return true; }

    static const char* const straightTerms[] = {"đi thẳng", "Đi thẳng", "tiếp tục", "Tiếp tục", "continue", "head ", "straight", "proceed"};
    if (hasAnyTerm(a, b, straightTerms, 8)) { out = 0; return true; }

    if (left) { out = 1; return true; }
    if (right) { out = 2; return true; }
    return false;
}

bool parseNavNotice(const Notice& notice, NavCue& out) {
    out = NavCue{};
    if (!isGoogleMaps(notice.app) && strcmp(notice.app, "com.apple.Maps") != 0) return false;
    static const char* const nonNavTerms[] = {
        "đánh giá", "Đánh giá", "rate ", "review",
        "chia sẻ vị trí", "timeline", "dòng thời gian",
        "lưu địa điểm"
    };
    if (hasAnyTerm(notice.title, notice.message, nonNavTerms, 8)) return false;

    bool titleIsDist = false, msgIsDist = false;
    bool hasDist = extractDistance(notice.title, out.distanceMetres, out.distanceText, titleIsDist);
    if (!hasDist) hasDist = extractDistance(notice.message, out.distanceMetres, out.distanceText, msgIsDist);

    uint8_t maneuver = 0;
    const bool hasManeuver = classifyNavManeuver(notice.title, notice.message, maneuver);
    if (!hasDist && !hasManeuver) return false;
    out.maneuver = hasManeuver ? maneuver : 0;

    if (titleIsDist && notice.message[0]) {
        strlcpy(out.instruction, notice.message, sizeof(out.instruction));
    } else if (msgIsDist && notice.title[0]) {
        strlcpy(out.instruction, notice.title, sizeof(out.instruction));
    } else if (notice.title[0] && notice.message[0]) {
        snprintf(out.instruction, sizeof(out.instruction), "%s - %s", notice.title, notice.message);
    } else if (notice.message[0]) {
        strlcpy(out.instruction, notice.message, sizeof(out.instruction));
    } else {
        strlcpy(out.instruction, notice.title, sizeof(out.instruction));
    }
    trimUtf8(out.instruction, sizeof(out.instruction));
    out.valid = true;
    return true;
}

bool isDismissAction(uint8_t category, const char* label) {
    if (category == 1) return false; // Never reject an incoming call via a trash button.
    return !strcmp(label, "Clear") || !strcmp(label, "Dismiss") || !strcmp(label, "Clear notification") ||
        !strcmp(label, "Xóa") || !strcmp(label, "Xoá") || !strcmp(label, "Xóa thông báo") || !strcmp(label, "Xoá thông báo");
}

uint64_t notificationDateKey(const char* date) {
    if(!date || strlen(date)!=15 || date[8]!='T') return 0;
    uint64_t key=0;
    for(int i=0;i<15;++i) if(i!=8) {
        if(date[i]<'0' || date[i]>'9') return 0;
        key=key*10+unsigned(date[i]-'0');
    }
    auto pair=[date](int index) { return (date[index]-'0')*10+date[index+1]-'0'; };
    const int year=pair(0)*100+pair(2), month=pair(4), day=pair(6);
    const int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(year<2000 || year>2099 || month<1 || month>12 || day<1 ||
       day>days[month-1]+(month==2 && leap(year) ? 1 : 0) || pair(9)>23 || pair(11)>59 || pair(13)>59) return 0;
    return key;
}

bool decodeMusicUpdate(const uint8_t* data, size_t size, MusicUpdate& update) {
    if (size < 3) return false;
    MusicField field;
    if (data[0] == 0 && data[1] <= 2) field = static_cast<MusicField>(data[1]);
    else if (data[0] == 2 && data[1] == 0) field = MusicField::Artist;
    else if (data[0] == 2 && data[1] == 2) field = MusicField::Title;
    else return false;
    update = MusicUpdate{};
    update.field = field;
    update.truncated = (data[2] & 1) != 0;
    const size_t length = size - 3 < sizeof(update.text) - 1 ? size - 3 : sizeof(update.text) - 1;
    memcpy(update.text, data + 3, length);
    trimUtf8(update.text, sizeof(update.text));
    return true;
}

uint16_t decodeMusicCommands(const uint8_t* data, size_t size) {
    uint16_t commands = 0;
    for (size_t i = 0; i < size; ++i) if (data[i] < 14) commands |= uint16_t(1) << data[i];
    return commands;
}
}
