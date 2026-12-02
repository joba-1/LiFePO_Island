/**
 * @file BmsWrite.h
 * @brief What may be written to the BMS (POST /api/bmsset): request, ranges, list of changes.
 *
 * Header-only, no Arduino dependency (native unit tests). The functions are templates over
 * the settings struct, so they take JbdBms::Settings_t on the device and a plain struct with
 * the same member names in the tests.
 *
 * Only the under-voltage protection of the BMS can be changed: cell level, its release and its second
 * (lower) level, pack level and its release, and the delay of the cell level. Everything else
 * (over voltage, current and temperature limits, capacity, balancer, shunt) is left alone, and the
 * library refuses to write registers that are not protection limits at all.
 *
 * Units as in the BMS: cell voltages mV, pack voltages 10 mV, delay seconds. The request carries
 * volts as typed by the user (2.95) and is converted here.
 *
 * The ranges are the safe side: a cell cut-off below 2.5 V is the BMS default and protects nothing
 * for LiFePO4 (the cliff of the weakest cell starts at 2.6 V), above 3.2 V the pack would be cut
 * while it still holds energy. A release needs 100 mV of hysteresis (cells recover about that much
 * at rest), so the BMS does not switch the discharge FET on and off again by itself.
 */
#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "JsonWriter.h"

namespace BmsWrite {

/// Absolute limits of what a request may ask for (only checked for fields in the request)
constexpr long CELL_UVP_MIN_MV = 2500, CELL_UVP_MAX_MV = 3200;
constexpr long CELL_UVP_HYSTERESIS_MV = 100;      ///< release at least this far above the cut-off
constexpr long CELL_RELEASE_MAX_MV = 3400;
constexpr long CELL_HIGH_MIN_MV = 2300;           ///< second (lower) cell level
constexpr long CELL_HIGH_GAP_MV = 50;             ///< ... at least this far below the first
constexpr long PACK_UVP_MIN_PER_CELL_CV = 250;    ///< 2.50 V per cell, in 10 mV
constexpr long PACK_UVP_MAX_PER_CELL_CV = 320;
constexpr long PACK_RELEASE_MAX_PER_CELL_CV = 340;
constexpr long PACK_HYSTERESIS_CV = 30;           ///< 0.30 V
constexpr long DELAY_MIN_S = 1, DELAY_MAX_S = 20;

/// Fields of a request; -1 = leave as it is. Raw BMS units.
struct Request {
    long cellUvpMv = -1;
    long cellUvpReleaseMv = -1;
    long cellUvpHighMv = -1;
    long packUvpCv = -1;          ///< 10 mV
    long packUvpReleaseCv = -1;   ///< 10 mV
    long cellUvpDelayS = -1;

    bool any() const {
        return cellUvpMv >= 0 || cellUvpReleaseMv >= 0 || cellUvpHighMv >= 0 || packUvpCv >= 0 ||
               packUvpReleaseCv >= 0 || cellUvpDelayS >= 0;
    }
};

/// "2.95" -> 2950 (scale 1000) or 295 (scale 100). Plain decimal numbers only, 0 < value < 100.
inline bool parseScaled(const char* text, long scale, long& out) {
    if (!text || !*text) return false;
    for (const char* p = text; *p; p++) {
        if (!((*p >= '0' && *p <= '9') || *p == '.')) return false;
    }
    char* end = nullptr;
    double v = strtod(text, &end);
    if (end == text || *end != '\0' || !(v > 0.0) || v >= 100.0) return false;
    out = lround(v * (double)scale);
    return true;
}

/// "2" -> 2 (whole seconds only)
inline bool parseWhole(const char* text, long& out) {
    if (!text || !*text) return false;
    long v = 0;
    for (const char* p = text; *p; p++) {
        if (*p < '0' || *p > '9' || v > 100000) return false;
        v = v * 10 + (*p - '0');
    }
    out = v;
    return true;
}

/**
 * @brief Put the request into @p want (a copy of @p cur) and check the result.
 * @return nullptr if it is acceptable, otherwise the reason (static text). @p want is only valid on nullptr.
 */
template <class S>
const char* apply(const S& cur, S& want, const Request& r) {
    long cells = cur.cells;
    if (cells < 1 || cells > 32) return "the BMS reports an invalid cell count";
    want = cur;

    if (r.cellUvpMv >= 0) {
        if (r.cellUvpMv < CELL_UVP_MIN_MV || r.cellUvpMv > CELL_UVP_MAX_MV) return "cellUvp must be 2.50 .. 3.20 V";
        want.cellUvp = (uint16_t)r.cellUvpMv;
    }
    if (r.cellUvpReleaseMv >= 0) {
        if (r.cellUvpReleaseMv > CELL_RELEASE_MAX_MV) return "cellUvpRelease must be at most 3.40 V";
        want.cellUvpRelease = (uint16_t)r.cellUvpReleaseMv;
    }
    if (r.cellUvpHighMv >= 0) {
        if (r.cellUvpHighMv < CELL_HIGH_MIN_MV) return "cellUvpHigh must be at least 2.30 V";
        want.cellUvpHigh = (uint16_t)r.cellUvpHighMv;
    }
    if (r.packUvpCv >= 0) {
        if (r.packUvpCv < cells * PACK_UVP_MIN_PER_CELL_CV || r.packUvpCv > cells * PACK_UVP_MAX_PER_CELL_CV)
            return "packUvp must be 2.50 .. 3.20 V per cell";
        want.packUvp = (uint16_t)r.packUvpCv;
    }
    if (r.packUvpReleaseCv >= 0) {
        if (r.packUvpReleaseCv > cells * PACK_RELEASE_MAX_PER_CELL_CV) return "packUvpRelease must be at most 3.40 V per cell";
        want.packUvpRelease = (uint16_t)r.packUvpReleaseCv;
    }
    if (r.cellUvpDelayS >= 0) {
        if (r.cellUvpDelayS < DELAY_MIN_S || r.cellUvpDelayS > DELAY_MAX_S) return "cellUvpDelay must be 1 .. 20 s";
        want.cellUvpDelay = (uint8_t)r.cellUvpDelayS;
    }

    // Relations hold for the final values, also for the ones that were not asked for
    if (want.cellUvpRelease < want.cellUvp + CELL_UVP_HYSTERESIS_MV)
        return "cellUvpRelease must be at least 100 mV above cellUvp (set both)";
    if (want.cellUvpRelease >= want.cellOvp) return "cellUvpRelease must be below the cell over voltage level";
    if (want.cellUvpHigh + CELL_HIGH_GAP_MV > want.cellUvp) return "cellUvpHigh must be at least 50 mV below cellUvp (set both)";
    if (want.packUvpRelease < want.packUvp + PACK_HYSTERESIS_CV)
        return "packUvpRelease must be at least 0.30 V above packUvp (set both)";
    if ((long)want.packUvpRelease * 10 > cells * (long)want.cellUvpRelease)
        return "packUvpRelease must not be above the cell release level times the cell count (set both)";
    return nullptr;
}

/// One changed value, for the answer and the log
struct Change {
    const char* name;
    const char* unit;
    long from, to;
    int decimals;   ///< of the volts shown (3: mV raw, 2: 10 mV raw, 0: seconds)
};

namespace detail {
inline void add(Change* out, size_t& n, size_t max, const char* name, const char* unit, long a, long b, int decimals) {
    if (a != b && n < max) out[n++] = Change{name, unit, a, b, decimals};
}
}  // namespace detail

/// The values that differ between @p a and @p b (only the six this module can change)
template <class S>
size_t changes(const S& a, const S& b, Change* out, size_t max) {
    size_t n = 0;
    detail::add(out, n, max, "cellUvp", "V", a.cellUvp, b.cellUvp, 3);
    detail::add(out, n, max, "cellUvpRelease", "V", a.cellUvpRelease, b.cellUvpRelease, 3);
    detail::add(out, n, max, "cellUvpHigh", "V", a.cellUvpHigh, b.cellUvpHigh, 3);
    detail::add(out, n, max, "packUvp", "V", a.packUvp, b.packUvp, 2);
    detail::add(out, n, max, "packUvpRelease", "V", a.packUvpRelease, b.packUvpRelease, 2);
    detail::add(out, n, max, "cellUvpDelay", "s", a.cellUvpDelay, b.cellUvpDelay, 0);
    return n;
}

/// [{"name":"cellUvp","unit":"V","from":2.200,"to":2.950},...] as a complete JSON array
inline bool writeChangesJson(char* out, size_t cap, const Change* c, size_t n) {
    JsonWriter w(out, cap);
    w.open('[');
    for (size_t i = 0; i < n; i++) {
        w.open('{');
        w.key("name"); w.string(c[i].name);
        w.key("unit"); w.string(c[i].unit);
        w.key("from"); w.fixed(c[i].from, c[i].decimals);
        w.key("to");   w.fixed(c[i].to, c[i].decimals);
        w.close('}');
    }
    w.close(']');
    return w.ok();
}

/// One line for the log: "cellUvp 2.200 -> 2.950 V, cellUvpRelease 2.600 -> 3.200 V"
inline size_t writeChangesText(char* out, size_t cap, const Change* c, size_t n) {
    size_t len = 0;
    if (cap) out[0] = '\0';
    for (size_t i = 0; i < n && len + 1 < cap; i++) {
        long div = 1;
        for (int d = 0; d < c[i].decimals; d++) div *= 10;
        int w;
        if (c[i].decimals) {
            w = snprintf(out + len, cap - len, "%s%s %ld.%0*ld -> %ld.%0*ld %s", i ? ", " : "", c[i].name,
                         c[i].from / div, c[i].decimals, c[i].from % div, c[i].to / div, c[i].decimals, c[i].to % div, c[i].unit);
        } else {
            w = snprintf(out + len, cap - len, "%s%s %ld -> %ld %s", i ? ", " : "", c[i].name, c[i].from, c[i].to, c[i].unit);
        }
        if (w < 0 || (size_t)w >= cap - len) { len = cap - 1; break; }
        len += (size_t)w;
    }
    return len;
}

}  // namespace BmsWrite
