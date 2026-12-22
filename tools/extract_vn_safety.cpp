#include <zlib.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {

inline int64_t zigzagDecode(uint64_t v) {
    return static_cast<int64_t>((v >> 1) ^ (0ULL - (v & 1ULL)));
}

struct PBReader {
    const uint8_t* data;
    size_t size;
    size_t pos = 0;

    bool eof() const { return pos >= size; }

    bool readVarint(uint64_t& out) {
        out = 0;
        int shift = 0;
        while (pos < size && shift <= 63) {
            uint8_t b = data[pos++];
            out |= uint64_t(b & 0x7F) << shift;
            if ((b & 0x80) == 0) return true;
            shift += 7;
        }
        return false;
    }

    bool readTag(uint32_t& field, uint32_t& wire) {
        uint64_t tag = 0;
        if (!readVarint(tag)) return false;
        field = uint32_t(tag >> 3);
        wire = uint32_t(tag & 0x07);
        return true;
    }

    bool readBytes(std::string_view& out) {
        uint64_t len = 0;
        if (!readVarint(len) || len > size - pos) return false;
        out = std::string_view(reinterpret_cast<const char*>(data + pos), size_t(len));
        pos += size_t(len);
        return true;
    }

    bool skip(uint32_t wire) {
        uint64_t v = 0;
        switch (wire) {
            case 0: return readVarint(v);
            case 1:
                if (size - pos < 8) return false;
                pos += 8;
                return true;
            case 2:
                if (!readVarint(v) || v > size - pos) return false;
                pos += size_t(v);
                return true;
            case 5:
                if (size - pos < 4) return false;
                pos += 4;
                return true;
            default:
                return false;
        }
    }
};

std::string toLower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back(char(std::tolower(c)));
    return out;
}

uint8_t parseSpeedLimit(std::string_view raw) {
    std::string lower = toLower(raw);
    size_t i = 0;
    while (i < lower.size() && std::isspace(static_cast<unsigned char>(lower[i]))) ++i;
    int val = 0;
    bool hasDigit = false;
    while (i < lower.size() && std::isdigit(static_cast<unsigned char>(lower[i]))) {
        val = val * 10 + (lower[i] - '0');
        hasDigit = true;
        if (val > 300) return 0;
        ++i;
    }
    if (!hasDigit) return 0;
    if (lower.find("mph") != std::string::npos) {
        val = int(std::lround(val * 1.60934));
    }
    if (val < 10 || val > 140) return 0;
    return uint8_t(val);
}

uint8_t parseTrafficSignSpeed(std::string_view raw) {
    // e.g. "VN:P.127[60]" or "VN:P.127;60" or "maxspeed"
    std::string lower = toLower(raw);
    auto pos = lower.find("p.127");
    if (pos == std::string::npos) pos = lower.find("p127");
    if (pos == std::string::npos) pos = lower.find("maxspeed");
    if (pos == std::string::npos) return 0;
    pos += 4;
    while (pos < lower.size()) {
        if (std::isdigit(static_cast<unsigned char>(lower[pos]))) {
            int val = 0;
            while (pos < lower.size() && std::isdigit(static_cast<unsigned char>(lower[pos]))) {
                val = val * 10 + (lower[pos] - '0');
                ++pos;
                if (val > 200) break;
            }
            if (val >= 20 && val <= 120) return uint8_t(val);
        } else {
            ++pos;
        }
    }
    return 0;
}

uint8_t parseLanes(std::string_view raw) {
    int v = 0;
    for (unsigned char c : raw) {
        if (std::isdigit(c)) {
            v = v * 10 + (c - '0');
            if (v > 20) return 20;
        } else if (v > 0) {
            break;
        }
    }
    return uint8_t(v);
}

enum RoadClass : uint8_t {
    RC_OTHER = 0,
    RC_MOTORWAY = 1,
    RC_TRUNK = 2,
    RC_PRIMARY = 3,
    RC_SECONDARY = 4,
    RC_TERTIARY = 5,
    RC_RESIDENTIAL = 6,
    RC_LIVING_STREET = 7
};

uint8_t classifyHighway(std::string_view h) {
    if (h == "motorway" || h == "motorway_link") return RC_MOTORWAY;
    if (h == "trunk" || h == "trunk_link") return RC_TRUNK;
    if (h == "primary" || h == "primary_link") return RC_PRIMARY;
    if (h == "secondary" || h == "secondary_link") return RC_SECONDARY;
    if (h == "tertiary" || h == "tertiary_link") return RC_TERTIARY;
    if (h == "residential" || h == "unclassified") return RC_RESIDENTIAL;
    if (h == "living_street") return RC_LIVING_STREET;
    return RC_OTHER;
}

struct HazardRec {
    int32_t latE5;
    int32_t lonE5;
    uint8_t kind;
    uint8_t maxspeedKmh;
    uint16_t reserved = 0;
};

struct UrbanRec {
    int32_t latE5;
    int32_t lonE5;
    uint16_t radiusMetres;
    uint16_t reserved = 0;
};

struct WayDraft {
    uint8_t roadClass = 0;
    uint8_t maxspeedKmh = 0;
    uint8_t motoMaxspeedKmh = 0;
    uint8_t flags = 0;
    std::vector<int64_t> refs;
};

struct PointE5 {
    int32_t latE5;
    int32_t lonE5;
};

struct WayOut {
    uint8_t maxspeedKmh;
    uint8_t motoMaxspeedKmh;
    uint8_t flags;
    std::vector<PointE5> pts;
};

static inline double degToRad(double d) { return d * 3.14159265358979323846 / 180.0; }

double perpDistMetres(const PointE5& p, const PointE5& a, const PointE5& b) {
    constexpr double SCALE = 6371000.0 * 3.14159265358979323846 / 180.0 * 1e-5;
    double xscale = SCALE * std::cos(degToRad(p.latE5 * 1e-5));
    double ax = (a.lonE5 - p.lonE5) * xscale, ay = (a.latE5 - p.latE5) * SCALE;
    double bx = (b.lonE5 - p.lonE5) * xscale, by = (b.latE5 - p.latE5) * SCALE;
    double dx = bx - ax, dy = by - ay;
    double lenSq = dx * dx + dy * dy;
    double t = lenSq > 0.0 ? std::max(0.0, std::min(1.0, -(ax * dx + ay * dy) / lenSq)) : 0.0;
    return std::hypot(ax + t * dx, ay + t * dy);
}

void dpSimplifyRec(const std::vector<PointE5>& pts, size_t lo, size_t hi, double tol, std::vector<uint8_t>& keep) {
    if (hi <= lo + 1) return;
    double maxD = -1.0;
    size_t idx = lo;
    for (size_t i = lo + 1; i < hi; ++i) {
        double d = perpDistMetres(pts[i], pts[lo], pts[hi]);
        if (d > maxD) {
            maxD = d;
            idx = i;
        }
    }
    if (maxD > tol) {
        keep[idx] = 1;
        dpSimplifyRec(pts, lo, idx, tol, keep);
        dpSimplifyRec(pts, idx, hi, tol, keep);
    }
}

std::vector<PointE5> simplifyWay(const std::vector<PointE5>& pts, double tolMetres) {
    if (pts.size() <= 2) return pts;
    std::vector<uint8_t> keep(pts.size(), 0);
    keep.front() = 1;
    keep.back() = 1;
    dpSimplifyRec(pts, 0, pts.size() - 1, tolMetres, keep);
    std::vector<PointE5> out;
    out.reserve(pts.size());
    for (size_t i = 0; i < pts.size(); ++i) {
        if (keep[i]) out.push_back(pts[i]);
    }
    return out;
}

bool readBE32(FILE* f, uint32_t& out) {
    uint8_t b[4];
    if (std::fread(b, 1, 4, f) != 4) return false;
    out = (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) | (uint32_t(b[2]) << 8) | uint32_t(b[3]);
    return true;
}

bool readNextOSMDataBlob(FILE* f, std::vector<uint8_t>& outData, std::vector<uint8_t>& scratch) {
    while (true) {
        uint32_t headerLen = 0;
        if (!readBE32(f, headerLen)) return false;
        if (headerLen == 0 || headerLen > 64 * 1024) return false;
        std::vector<uint8_t> headerBuf(headerLen);
        if (std::fread(headerBuf.data(), 1, headerLen, f) != headerLen) return false;

        std::string_view type;
        uint64_t dataSize = 0;
        PBReader hr{headerBuf.data(), headerBuf.size()};
        while (!hr.eof()) {
            uint32_t field = 0, wire = 0;
            if (!hr.readTag(field, wire)) return false;
            if (field == 1 && wire == 2) {
                if (!hr.readBytes(type)) return false;
            } else if (field == 3 && wire == 0) {
                if (!hr.readVarint(dataSize)) return false;
            } else {
                if (!hr.skip(wire)) return false;
            }
        }
        if (dataSize > 64ULL * 1024ULL * 1024ULL) return false;
        if (type != "OSMData") {
            if (std::fseek(f, long(dataSize), SEEK_CUR) != 0) return false;
            continue;
        }
        scratch.resize(size_t(dataSize));
        if (dataSize > 0 && std::fread(scratch.data(), 1, size_t(dataSize), f) != size_t(dataSize)) return false;

        std::string_view raw, zlibData;
        uint64_t rawSize = 0;
        PBReader br{scratch.data(), scratch.size()};
        while (!br.eof()) {
            uint32_t field = 0, wire = 0;
            if (!br.readTag(field, wire)) return false;
            if (field == 1 && wire == 2) {
                if (!br.readBytes(raw)) return false;
            } else if (field == 2 && wire == 0) {
                if (!br.readVarint(rawSize)) return false;
            } else if (field == 3 && wire == 2) {
                if (!br.readBytes(zlibData)) return false;
            } else {
                if (!br.skip(wire)) return false;
            }
        }
        if (!raw.empty()) {
            outData.assign(reinterpret_cast<const uint8_t*>(raw.data()),
                           reinterpret_cast<const uint8_t*>(raw.data()) + raw.size());
            return true;
        }
        if (!zlibData.empty() && rawSize > 0 && rawSize < 128ULL * 1024ULL * 1024ULL) {
            outData.resize(size_t(rawSize));
            uLongf destLen = uLongf(rawSize);
            int rc = uncompress(outData.data(), &destLen,
                                reinterpret_cast<const Bytef*>(zlibData.data()),
                                uLong(zlibData.size()));
            if (rc != Z_OK) return false;
            outData.resize(size_t(destLen));
            return true;
        }
        return false;
    }
}

void classifyNodeTags(const std::vector<std::pair<std::string_view, std::string_view>>& tags,
                      int32_t latE5, int32_t lonE5,
                      std::vector<HazardRec>& hazards,
                      std::vector<UrbanRec>& urban) {
    uint8_t hazardKind = 0;
    uint8_t maxspeed = 0;
    uint16_t urbanRadius = 0;

    for (const auto& [k, v] : tags) {
        if (k == "highway") {
            if (v == "speed_camera") hazardKind = std::max<uint8_t>(hazardKind, 1);
        } else if (k == "enforcement") {
            if (v == "maxspeed" || v == "speed") {
                if (hazardKind == 0) hazardKind = 1;
            } else if (v == "traffic_signals" || v == "red_light") {
                hazardKind = 2;
            }
        } else if (k == "railway") {
            if (v == "level_crossing") hazardKind = 3;
        } else if (k == "barrier") {
            if (v == "toll_booth") hazardKind = 4;
        } else if (k == "hazard") {
            if (v == "school_zone" || v == "children") {
                if (hazardKind == 0 || hazardKind == 6) hazardKind = 5;
            } else if (!v.empty()) {
                if (hazardKind == 0) hazardKind = 6;
            }
        } else if (k == "traffic_sign") {
            std::string lv = toLower(v);
            if (lv.find("vn:w.210") != std::string::npos || lv.find("vn:w.211") != std::string::npos ||
                lv.find("level_crossing") != std::string::npos) {
                hazardKind = 3;
            } else if (lv.find("vn:w.225") != std::string::npos || lv.find("school") != std::string::npos) {
                if (hazardKind == 0 || hazardKind == 6) hazardKind = 5;
            }
            uint8_t signSpd = parseTrafficSignSpeed(v);
            if (signSpd > 0) maxspeed = signSpd;
        } else if (k == "maxspeed") {
            uint8_t spd = parseSpeedLimit(v);
            if (spd > 0) maxspeed = spd;
        } else if (k == "place") {
            if (v == "city") urbanRadius = std::max<uint16_t>(urbanRadius, 8000);
            else if (v == "town") urbanRadius = std::max<uint16_t>(urbanRadius, 3000);
            else if (v == "suburb" || v == "quarter") urbanRadius = std::max<uint16_t>(urbanRadius, 1500);
        }
    }

    if (hazardKind > 0) {
        hazards.push_back(HazardRec{latE5, lonE5, hazardKind, maxspeed, 0});
    }
    if (urbanRadius > 0) {
        urban.push_back(UrbanRec{latE5, lonE5, urbanRadius, 0});
    }
}

bool parseNode(std::string_view slice, int64_t gran, int64_t latOff, int64_t lonOff,
               const std::vector<std::string_view>& st,
               std::vector<std::pair<std::string_view, std::string_view>>& tagBuf,
               std::vector<HazardRec>& hazards,
               std::vector<UrbanRec>& urban,
               const std::unordered_map<int64_t, uint32_t>* neededMap,
               std::vector<PointE5>* resolvedCoords) {
    int64_t id = 0, lat = 0, lon = 0;
    std::vector<uint32_t> keys, vals;
    PBReader r{reinterpret_cast<const uint8_t*>(slice.data()), slice.size()};
    while (!r.eof()) {
        uint32_t field = 0, wire = 0;
        if (!r.readTag(field, wire)) return false;
        if (field == 1 && wire == 0) {
            uint64_t v = 0; if (!r.readVarint(v)) return false;
            id = int64_t(v);
        } else if (field == 8 && wire == 0) {
            uint64_t v = 0; if (!r.readVarint(v)) return false;
            lat = zigzagDecode(v);
        } else if (field == 9 && wire == 0) {
            uint64_t v = 0; if (!r.readVarint(v)) return false;
            lon = zigzagDecode(v);
        } else if (field == 2 && wire == 2) {
            std::string_view pk; if (!r.readBytes(pk)) return false;
            PBReader pr{reinterpret_cast<const uint8_t*>(pk.data()), pk.size()};
            while (!pr.eof()) { uint64_t v = 0; if (!pr.readVarint(v)) return false; keys.push_back(uint32_t(v)); }
        } else if (field == 2 && wire == 0) {
            uint64_t v = 0; if (!r.readVarint(v)) return false; keys.push_back(uint32_t(v));
        } else if (field == 3 && wire == 2) {
            std::string_view pk; if (!r.readBytes(pk)) return false;
            PBReader pr{reinterpret_cast<const uint8_t*>(pk.data()), pk.size()};
            while (!pr.eof()) { uint64_t v = 0; if (!pr.readVarint(v)) return false; vals.push_back(uint32_t(v)); }
        } else if (field == 3 && wire == 0) {
            uint64_t v = 0; if (!r.readVarint(v)) return false; vals.push_back(uint32_t(v));
        } else {
            if (!r.skip(wire)) return false;
        }
    }
    int32_t latE5 = int32_t(std::llround(double(latOff + gran * lat) * 1e-4));
    int32_t lonE5 = int32_t(std::llround(double(lonOff + gran * lon) * 1e-4));

    if (neededMap && resolvedCoords) {
        auto it = neededMap->find(id);
        if (it != neededMap->end()) (*resolvedCoords)[it->second] = PointE5{latE5, lonE5};
        return true;
    }

    if (!keys.empty() && keys.size() == vals.size()) {
        tagBuf.clear();
        for (size_t i = 0; i < keys.size(); ++i) {
            if (keys[i] < st.size() && vals[i] < st.size()) {
                tagBuf.emplace_back(st[keys[i]], st[vals[i]]);
            }
        }
        classifyNodeTags(tagBuf, latE5, lonE5, hazards, urban);
    }
    return true;
}

bool parseDenseNodes(std::string_view slice, int64_t gran, int64_t latOff, int64_t lonOff,
                     const std::vector<std::string_view>& st,
                     std::vector<std::pair<std::string_view, std::string_view>>& tagBuf,
                     std::vector<HazardRec>& hazards,
                     std::vector<UrbanRec>& urban,
                     const std::unordered_map<int64_t, uint32_t>* neededMap,
                     std::vector<PointE5>* resolvedCoords) {
    std::string_view idsB, latsB, lonsB, kvB;
    PBReader r{reinterpret_cast<const uint8_t*>(slice.data()), slice.size()};
    while (!r.eof()) {
        uint32_t field = 0, wire = 0;
        if (!r.readTag(field, wire)) return false;
        if (field == 1 && wire == 2) { if (!r.readBytes(idsB)) return false; }
        else if (field == 8 && wire == 2) { if (!r.readBytes(latsB)) return false; }
        else if (field == 9 && wire == 2) { if (!r.readBytes(lonsB)) return false; }
        else if (field == 10 && wire == 2) { if (!r.readBytes(kvB)) return false; }
        else { if (!r.skip(wire)) return false; }
    }
    PBReader idR{reinterpret_cast<const uint8_t*>(idsB.data()), idsB.size()};
    PBReader latR{reinterpret_cast<const uint8_t*>(latsB.data()), latsB.size()};
    PBReader lonR{reinterpret_cast<const uint8_t*>(lonsB.data()), lonsB.size()};
    PBReader kvR{reinterpret_cast<const uint8_t*>(kvB.data()), kvB.size()};

    int64_t id = 0, lat = 0, lon = 0;
    while (!idR.eof() && !latR.eof() && !lonR.eof()) {
        uint64_t dv = 0;
        if (!idR.readVarint(dv)) return false;
        id += zigzagDecode(dv);
        if (!latR.readVarint(dv)) return false;
        lat += zigzagDecode(dv);
        if (!lonR.readVarint(dv)) return false;
        lon += zigzagDecode(dv);

        int32_t latE5 = int32_t(std::llround(double(latOff + gran * lat) * 1e-4));
        int32_t lonE5 = int32_t(std::llround(double(lonOff + gran * lon) * 1e-4));

        if (neededMap && resolvedCoords) {
            auto it = neededMap->find(id);
            if (it != neededMap->end()) (*resolvedCoords)[it->second] = PointE5{latE5, lonE5};
            continue;
        }

        if (!kvB.empty()) {
            tagBuf.clear();
            while (!kvR.eof()) {
                uint64_t kIdx = 0;
                if (!kvR.readVarint(kIdx)) return false;
                if (kIdx == 0) break;
                uint64_t vIdx = 0;
                if (!kvR.readVarint(vIdx)) return false;
                if (kIdx < st.size() && vIdx < st.size()) {
                    tagBuf.emplace_back(st[kIdx], st[vIdx]);
                }
            }
            if (!tagBuf.empty()) {
                classifyNodeTags(tagBuf, latE5, lonE5, hazards, urban);
            }
        }
    }
    return true;
}

bool parseWay(std::string_view slice, const std::vector<std::string_view>& st,
              std::vector<WayDraft>& ways, std::vector<int64_t>& neededIds) {
    std::vector<uint32_t> keys, vals;
    std::string_view refsB;
    PBReader r{reinterpret_cast<const uint8_t*>(slice.data()), slice.size()};
    while (!r.eof()) {
        uint32_t field = 0, wire = 0;
        if (!r.readTag(field, wire)) return false;
        if (field == 2 && wire == 2) {
            std::string_view pk; if (!r.readBytes(pk)) return false;
            PBReader pr{reinterpret_cast<const uint8_t*>(pk.data()), pk.size()};
            while (!pr.eof()) { uint64_t v = 0; if (!pr.readVarint(v)) return false; keys.push_back(uint32_t(v)); }
        } else if (field == 3 && wire == 2) {
            std::string_view pk; if (!r.readBytes(pk)) return false;
            PBReader pr{reinterpret_cast<const uint8_t*>(pk.data()), pk.size()};
            while (!pr.eof()) { uint64_t v = 0; if (!pr.readVarint(v)) return false; vals.push_back(uint32_t(v)); }
        } else if (field == 8 && wire == 2) {
            if (!r.readBytes(refsB)) return false;
        } else {
            if (!r.skip(wire)) return false;
        }
    }
    if (keys.empty() || keys.size() != vals.size() || refsB.empty()) return true;

    std::string_view highway;
    uint8_t maxspeed = 0, motoMaxspeed = 0, lanes = 0;
    bool oneway = false, dual = false, urbanHint = false, ruralHint = false;

    for (size_t i = 0; i < keys.size(); ++i) {
        if (keys[i] >= st.size() || vals[i] >= st.size()) continue;
        std::string_view k = st[keys[i]], v = st[vals[i]];
        if (k == "highway") highway = v;
        else if (k == "maxspeed") {
            uint8_t s = parseSpeedLimit(v);
            if (s > 0) maxspeed = s;
        } else if (k == "maxspeed:motorcycle") {
            uint8_t s = parseSpeedLimit(v);
            if (s > 0) motoMaxspeed = s;
        } else if (k == "lanes") {
            lanes = parseLanes(v);
        } else if (k == "oneway") {
            if (v == "yes" || v == "1" || v == "true") oneway = true;
        } else if (k == "dual_carriageway") {
            if (v == "yes" || v == "1" || v == "true") dual = true;
        } else if (k == "urban") {
            if (v == "yes" || v == "1" || v == "true") urbanHint = true;
        } else if (k == "source:maxspeed" || k == "maxspeed:type") {
            std::string lv = toLower(v);
            if (lv.find("urban") != std::string::npos) urbanHint = true;
            if (lv.find("rural") != std::string::npos) ruralHint = true;
        }
    }

    if (highway.empty()) return true;
    uint8_t rc = classifyHighway(highway);
    bool keepExplicit = (maxspeed > 0 || motoMaxspeed > 0);
    bool keepMajor = (rc == RC_MOTORWAY || rc == RC_TRUNK || rc == RC_PRIMARY || rc == RC_SECONDARY);
    if (!keepExplicit && !keepMajor) return true;

    if (rc == RC_RESIDENTIAL || rc == RC_LIVING_STREET) urbanHint = true;
    bool isDualOrMultiOneWay = dual || (oneway && (lanes >= 2 || rc == RC_MOTORWAY || (rc == RC_TRUNK && lanes != 1)));

    uint8_t flags = (rc & 0x07);
    if (isDualOrMultiOneWay) flags |= 0x08;
    if (urbanHint) flags |= 0x10;
    if (ruralHint) flags |= 0x20;

    WayDraft w;
    w.roadClass = rc;
    w.maxspeedKmh = maxspeed;
    w.motoMaxspeedKmh = motoMaxspeed;
    w.flags = flags;

    PBReader refR{reinterpret_cast<const uint8_t*>(refsB.data()), refsB.size()};
    int64_t ref = 0;
    while (!refR.eof()) {
        uint64_t dv = 0;
        if (!refR.readVarint(dv)) return false;
        ref += zigzagDecode(dv);
        w.refs.push_back(ref);
        neededIds.push_back(ref);
    }
    if (w.refs.size() >= 2) {
        ways.push_back(std::move(w));
    }
    return true;
}

void processPrimitiveBlock(const std::vector<uint8_t>& block,
                           std::vector<HazardRec>& hazards,
                           std::vector<UrbanRec>& urban,
                           std::vector<WayDraft>& ways,
                           std::vector<int64_t>& neededIds,
                           const std::unordered_map<int64_t, uint32_t>* neededMap,
                           std::vector<PointE5>* resolvedCoords) {
    std::vector<std::string_view> st;
    std::vector<std::string_view> groups;
    int64_t gran = 100, latOff = 0, lonOff = 0;

    PBReader r{block.data(), block.size()};
    while (!r.eof()) {
        uint32_t field = 0, wire = 0;
        if (!r.readTag(field, wire)) return;
        if (field == 1 && wire == 2) {
            std::string_view tbl;
            if (!r.readBytes(tbl)) return;
            PBReader tr{reinterpret_cast<const uint8_t*>(tbl.data()), tbl.size()};
            while (!tr.eof()) {
                uint32_t tf = 0, tw = 0;
                if (!tr.readTag(tf, tw)) return;
                if (tf == 1 && tw == 2) {
                    std::string_view s;
                    if (!tr.readBytes(s)) return;
                    st.push_back(s);
                } else {
                    if (!tr.skip(tw)) return;
                }
            }
        } else if (field == 2 && wire == 2) {
            std::string_view grp;
            if (!r.readBytes(grp)) return;
            groups.push_back(grp);
        } else if (field == 17 && wire == 0) {
            uint64_t v = 0; if (!r.readVarint(v)) return;
            gran = int64_t(v);
        } else if (field == 19 && wire == 0) {
            uint64_t v = 0; if (!r.readVarint(v)) return;
            latOff = int64_t(v);
        } else if (field == 20 && wire == 0) {
            uint64_t v = 0; if (!r.readVarint(v)) return;
            lonOff = int64_t(v);
        } else {
            if (!r.skip(wire)) return;
        }
    }

    std::vector<std::pair<std::string_view, std::string_view>> tagBuf;
    tagBuf.reserve(16);

    for (std::string_view grp : groups) {
        PBReader gr{reinterpret_cast<const uint8_t*>(grp.data()), grp.size()};
        while (!gr.eof()) {
            uint32_t field = 0, wire = 0;
            if (!gr.readTag(field, wire)) return;
            if (field == 1 && wire == 2) {
                std::string_view node;
                if (!gr.readBytes(node)) return;
                parseNode(node, gran, latOff, lonOff, st, tagBuf, hazards, urban, neededMap, resolvedCoords);
            } else if (field == 2 && wire == 2) {
                std::string_view dense;
                if (!gr.readBytes(dense)) return;
                parseDenseNodes(dense, gran, latOff, lonOff, st, tagBuf, hazards, urban, neededMap, resolvedCoords);
            } else if (field == 3 && wire == 2) {
                std::string_view way;
                if (!gr.readBytes(way)) return;
                if (!neededMap) parseWay(way, st, ways, neededIds);
            } else {
                if (!gr.skip(wire)) return;
            }
        }
    }
}

size_t computeOutputBytes(const std::vector<HazardRec>& hazards,
                          const std::vector<UrbanRec>& urban,
                          const std::vector<WayOut>& ways) {
    size_t total = 24 + hazards.size() * 12 + urban.size() * 12;
    for (const auto& w : ways) {
        total += 6 + w.pts.size() * 8;
    }
    return total;
}

void writeU32(FILE* f, uint32_t v) { std::fwrite(&v, 4, 1, f); }
void writeU16(FILE* f, uint16_t v) { std::fwrite(&v, 2, 1, f); }
void writeU8(FILE* f, uint8_t v) { std::fwrite(&v, 1, 1, f); }
void writeI32(FILE* f, int32_t v) { std::fwrite(&v, 4, 1, f); }

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "Usage: %s <input.osm.pbf> <output_vn_safety.bin>\n", argv[0]);
        return 1;
    }

    FILE* f = std::fopen(argv[1], "rb");
    if (!f) {
        std::perror("fopen input");
        return 1;
    }

    std::vector<HazardRec> hazards;
    std::vector<UrbanRec> urban;
    std::vector<WayDraft> drafts;
    std::vector<int64_t> neededIds;
    std::vector<uint8_t> block, scratch;

    std::printf("Pass 1: scanning %s...\n", argv[1]);
    size_t blockCount = 0;
    while (readNextOSMDataBlob(f, block, scratch)) {
        processPrimitiveBlock(block, hazards, urban, drafts, neededIds, nullptr, nullptr);
        ++blockCount;
    }
    std::printf("Pass 1 done (%zu blocks): hazards=%zu urban=%zu ways=%zu rawNodeRefs=%zu\n",
                blockCount, hazards.size(), urban.size(), drafts.size(), neededIds.size());

    std::sort(neededIds.begin(), neededIds.end());
    neededIds.erase(std::unique(neededIds.begin(), neededIds.end()), neededIds.end());
    std::unordered_map<int64_t, uint32_t> neededMap;
    neededMap.reserve(neededIds.size() * 2 + 16);
    for (size_t i = 0; i < neededIds.size(); ++i) {
        neededMap.emplace(neededIds[i], uint32_t(i));
    }
    std::vector<PointE5> resolved(neededIds.size(), PointE5{0, 0});

    std::rewind(f);
    std::printf("Pass 2: resolving %zu unique node coordinates...\n", neededIds.size());
    while (readNextOSMDataBlob(f, block, scratch)) {
        processPrimitiveBlock(block, hazards, urban, drafts, neededIds, &neededMap, &resolved);
    }
    std::fclose(f);

    // Filter out duplicate/invalid hazards (0,0) and keep within Vietnam bbox
    hazards.erase(std::remove_if(hazards.begin(), hazards.end(), [](const HazardRec& h) {
        return h.latE5 < 800000 || h.latE5 > 2360000 || h.lonE5 < 10200000 || h.lonE5 > 11000000;
    }), hazards.end());
    urban.erase(std::remove_if(urban.begin(), urban.end(), [](const UrbanRec& u) {
        return u.latE5 < 800000 || u.latE5 > 2360000 || u.lonE5 < 10200000 || u.lonE5 > 11000000;
    }), urban.end());

    auto buildWays = [&](double tol, bool dropSecondaryNoMaxspeed, bool dropPrimaryNoMaxspeed) {
        std::vector<WayOut> out;
        out.reserve(drafts.size());
        for (const auto& d : drafts) {
            bool hasMax = (d.maxspeedKmh > 0 || d.motoMaxspeedKmh > 0);
            if (!hasMax && dropSecondaryNoMaxspeed && d.roadClass == RC_SECONDARY) continue;
            if (!hasMax && dropPrimaryNoMaxspeed && d.roadClass == RC_PRIMARY) continue;
            std::vector<PointE5> pts;
            pts.reserve(d.refs.size());
            for (int64_t ref : d.refs) {
                auto it = neededMap.find(ref);
                if (it == neededMap.end()) continue;
                PointE5 p = resolved[it->second];
                if (p.latE5 == 0 && p.lonE5 == 0) continue;
                pts.push_back(p);
            }
            if (pts.size() < 2) continue;
            auto simp = simplifyWay(pts, tol);
            if (simp.size() < 2) continue;
            // Split extremely long ways to stay inside uint16 pointCount
            for (size_t i = 0; i + 1 < simp.size(); ) {
                size_t chunk = std::min<size_t>(simp.size() - i, 4000);
                std::vector<PointE5> slice(simp.begin() + i, simp.begin() + i + chunk);
                out.push_back(WayOut{d.maxspeedKmh, d.motoMaxspeedKmh, d.flags, std::move(slice)});
                i += (chunk == simp.size() - i) ? chunk : (chunk - 1);
            }
        }
        return out;
    };

    constexpr size_t TARGET_MAX_BYTES = 3500000;  // 3.5 MB
    std::vector<WayOut> waysOut;
    struct Attempt { double tol; bool dropSec; bool dropPri; const char* label; };
    const Attempt attempts[] = {
        {18.0, false, false, "tol=18m all major"},
        {28.0, false, false, "tol=28m all major"},
        {35.0, true,  false, "tol=35m drop secondary(no maxspeed)"},
        {45.0, true,  false, "tol=45m drop secondary(no maxspeed)"},
        {55.0, true,  true,  "tol=55m drop primary+secondary(no maxspeed)"},
    };
    for (const auto& a : attempts) {
        waysOut = buildWays(a.tol, a.dropSec, a.dropPri);
        size_t sz = computeOutputBytes(hazards, urban, waysOut);
        std::printf("Compact attempt [%s]: ways=%zu size=%.2f MB\n", a.label, waysOut.size(), sz / (1024.0 * 1024.0));
        if (sz <= TARGET_MAX_BYTES) break;
    }

    size_t maxspeedWays = 0;
    size_t totalPts = 0;
    for (const auto& w : waysOut) {
        if (w.maxspeedKmh > 0 || w.motoMaxspeedKmh > 0) ++maxspeedWays;
        totalPts += w.pts.size();
    }

    FILE* out = std::fopen(argv[2], "wb");
    if (!out) {
        std::perror("fopen output");
        return 1;
    }
    std::fwrite("HUDS", 1, 4, out);
    writeU32(out, 1);  // version
    writeU32(out, uint32_t(hazards.size()));
    writeU32(out, uint32_t(urban.size()));
    writeU32(out, uint32_t(waysOut.size()));
    writeU32(out, 0);  // reserved

    for (const auto& h : hazards) {
        writeI32(out, h.latE5);
        writeI32(out, h.lonE5);
        writeU8(out, h.kind);
        writeU8(out, h.maxspeedKmh);
        writeU16(out, 0);
    }
    for (const auto& u : urban) {
        writeI32(out, u.latE5);
        writeI32(out, u.lonE5);
        writeU16(out, u.radiusMetres);
        writeU16(out, 0);
    }
    for (const auto& w : waysOut) {
        writeU8(out, w.maxspeedKmh);
        writeU8(out, w.motoMaxspeedKmh);
        writeU8(out, w.flags);
        writeU8(out, 0);
        writeU16(out, uint16_t(w.pts.size()));
        for (const auto& p : w.pts) {
            writeI32(out, p.latE5);
            writeI32(out, p.lonE5);
        }
    }
    size_t finalSize = size_t(std::ftell(out));
    std::fclose(out);

    size_t counts[7] = {};
    for (const auto& h : hazards) if (h.kind < 7) ++counts[h.kind];
    std::printf("Wrote %s (%.2f MB): ways=%zu (explicitMaxspeed=%zu, pts=%zu), urban=%zu, hazards=%zu "
                "[cam=%zu red=%zu rail=%zu toll=%zu school=%zu danger=%zu]\n",
                argv[2], finalSize / (1024.0 * 1024.0),
                waysOut.size(), maxspeedWays, totalPts,
                urban.size(), hazards.size(),
                counts[1], counts[2], counts[3], counts[4], counts[5], counts[6]);
    return 0;
}
