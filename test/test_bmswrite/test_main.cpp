#include <unity.h>
#include <string.h>

#include "BmsWrite.h"

void setUp() {}
void tearDown() {}

// Same member names as JbdBms::Settings_t
struct Settings {
    uint16_t designCapacity, cycleCapacity, cellVoltage100, cellVoltage80, cellVoltage60, cellVoltage40;
    uint16_t cellVoltage20, cellVoltage0, selfDischarge;
    uint16_t packOvp, packOvpRelease, packUvp, packUvpRelease;
    uint16_t cellOvp, cellOvpRelease, cellUvp, cellUvpRelease, cellOvpHigh, cellUvpHigh;
    uint8_t cellUvpDelay, cellOvpDelay, packUvpDelay, packOvpDelay, highDelays, shortCircuitRelease;
    int16_t chargeOcp, dischargeOcp;
    uint8_t chargeOcpDelay, chargeOcpRelease, dischargeOcpDelay, dischargeOcpRelease;
    uint16_t chargeOvertemp, chargeOvertempRelease, chargeUndertemp, chargeUndertempRelease;
    uint16_t dischargeOvertemp, dischargeOvertempRelease, dischargeUndertemp, dischargeUndertempRelease;
    uint16_t balanceStart, balanceWindow, shuntResistance, functionConfig, ntcConfig, cells;
};

// The island's BMS as read on 2026-11-15
static Settings island() {
    Settings s;
    memset(&s, 0, sizeof(s));
    s.designCapacity = 27200; s.cycleCapacity = 27200;
    s.cellVoltage100 = 3550; s.cellVoltage0 = 2800;
    s.packOvp = 1500; s.packOvpRelease = 1440; s.packUvp = 880; s.packUvpRelease = 1040;
    s.cellOvp = 3750; s.cellOvpRelease = 3600; s.cellUvp = 2200; s.cellUvpRelease = 2600;
    s.cellOvpHigh = 3900; s.cellUvpHigh = 2000;
    s.cellUvpDelay = 2; s.cellOvpDelay = 2; s.packUvpDelay = 2; s.packOvpDelay = 2;
    s.chargeOcp = 4500; s.dischargeOcp = -4500;
    s.balanceStart = 3300; s.balanceWindow = 15; s.shuntResistance = 4; s.functionConfig = 6; s.ntcConfig = 3; s.cells = 4;
    return s;
}

static BmsWrite::Request proposal() {
    BmsWrite::Request r;
    r.cellUvpMv = 2950; r.cellUvpReleaseMv = 3200; r.cellUvpHighMv = 2800;
    r.packUvpCv = 1160; r.packUvpReleaseCv = 1260; r.cellUvpDelayS = 3;
    return r;
}

void test_parse_scaled() {
    long v = 0;
    TEST_ASSERT_TRUE(BmsWrite::parseScaled("2.95", 1000, v)); TEST_ASSERT_EQUAL(2950, v);
    TEST_ASSERT_TRUE(BmsWrite::parseScaled("11.6", 100, v));  TEST_ASSERT_EQUAL(1160, v);
    TEST_ASSERT_TRUE(BmsWrite::parseScaled("3", 1000, v));    TEST_ASSERT_EQUAL(3000, v);
    TEST_ASSERT_TRUE(BmsWrite::parseScaled("2.9500", 1000, v)); TEST_ASSERT_EQUAL(2950, v);
    TEST_ASSERT_TRUE(BmsWrite::parseScaled("12.63", 100, v)); TEST_ASSERT_EQUAL(1263, v);
    TEST_ASSERT_FALSE(BmsWrite::parseScaled("", 1000, v));
    TEST_ASSERT_FALSE(BmsWrite::parseScaled(nullptr, 1000, v));
    TEST_ASSERT_FALSE(BmsWrite::parseScaled("2,95", 1000, v));
    TEST_ASSERT_FALSE(BmsWrite::parseScaled("-1", 1000, v));
    TEST_ASSERT_FALSE(BmsWrite::parseScaled("1e3", 1000, v));
    TEST_ASSERT_FALSE(BmsWrite::parseScaled("abc", 1000, v));
    TEST_ASSERT_FALSE(BmsWrite::parseScaled("0", 1000, v));
    TEST_ASSERT_FALSE(BmsWrite::parseScaled("100", 1000, v));
    TEST_ASSERT_FALSE(BmsWrite::parseScaled("2.9.5", 1000, v));
    TEST_ASSERT_FALSE(BmsWrite::parseScaled("2.95 ", 1000, v));
}

void test_parse_whole() {
    long v = 0;
    TEST_ASSERT_TRUE(BmsWrite::parseWhole("3", v)); TEST_ASSERT_EQUAL(3, v);
    TEST_ASSERT_TRUE(BmsWrite::parseWhole("20", v)); TEST_ASSERT_EQUAL(20, v);
    TEST_ASSERT_FALSE(BmsWrite::parseWhole("", v));
    TEST_ASSERT_FALSE(BmsWrite::parseWhole("2.5", v));
    TEST_ASSERT_FALSE(BmsWrite::parseWhole("-2", v));
    TEST_ASSERT_FALSE(BmsWrite::parseWhole("99999999999999", v));
}

void test_proposal_is_accepted() {
    Settings cur = island(), want;
    TEST_ASSERT_NULL(BmsWrite::apply(cur, want, proposal()));
    TEST_ASSERT_EQUAL(2950, want.cellUvp);
    TEST_ASSERT_EQUAL(3200, want.cellUvpRelease);
    TEST_ASSERT_EQUAL(2800, want.cellUvpHigh);
    TEST_ASSERT_EQUAL(1160, want.packUvp);
    TEST_ASSERT_EQUAL(1260, want.packUvpRelease);
    TEST_ASSERT_EQUAL(3, want.cellUvpDelay);
    // everything else stays as it was
    TEST_ASSERT_EQUAL(cur.cellOvp, want.cellOvp);
    TEST_ASSERT_EQUAL(cur.cellOvpDelay, want.cellOvpDelay);
    TEST_ASSERT_EQUAL(cur.packUvpDelay, want.packUvpDelay);
    TEST_ASSERT_EQUAL(cur.dischargeOcp, want.dischargeOcp);
    TEST_ASSERT_EQUAL(cur.cells, want.cells);
    TEST_ASSERT_EQUAL(cur.shuntResistance, want.shuntResistance);
    TEST_ASSERT_EQUAL(cur.designCapacity, want.designCapacity);
}

void test_nothing_requested() {
    BmsWrite::Request r;
    TEST_ASSERT_FALSE(r.any());
    r.cellUvpDelayS = 3;
    TEST_ASSERT_TRUE(r.any());
    Settings cur = island(), want;
    BmsWrite::Request none;
    TEST_ASSERT_NULL(BmsWrite::apply(cur, want, none));   // the current values are consistent
    TEST_ASSERT_EQUAL_MEMORY(&cur, &want, sizeof(cur));
}

void test_ranges_of_requested_fields() {
    Settings cur = island(), want;
    BmsWrite::Request r;
    r = proposal(); r.cellUvpMv = 2400;      TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
    r = proposal(); r.cellUvpMv = 3300;      TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
    r = proposal(); r.cellUvpMv = 2500; r.cellUvpReleaseMv = 2700; r.cellUvpHighMv = 2400;
    r.packUvpCv = 1000; r.packUvpReleaseCv = 1040;
    TEST_ASSERT_NULL(BmsWrite::apply(cur, want, r));     // the lower end is still fine
    r = proposal(); r.cellUvpReleaseMv = 3500; TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
    r = proposal(); r.cellUvpHighMv = 2200;  TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
    r = proposal(); r.packUvpCv = 900;       TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
    r = proposal(); r.packUvpCv = 1300;      TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
    r = proposal(); r.packUvpReleaseCv = 1400; TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
    r = proposal(); r.cellUvpDelayS = 0;     TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
    r = proposal(); r.cellUvpDelayS = 21;    TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
}

void test_untouched_field_below_range_is_not_a_problem() {
    // the island's cellUvpHigh is 2.0 V, below the 2.3 V minimum of a request: fine while it is not touched
    Settings cur = island(), want;
    BmsWrite::Request r;
    r.cellUvpMv = 2950; r.cellUvpReleaseMv = 3200; r.packUvpCv = 1160; r.packUvpReleaseCv = 1260;
    TEST_ASSERT_NULL(BmsWrite::apply(cur, want, r));
    TEST_ASSERT_EQUAL(2000, want.cellUvpHigh);
}

void test_relations_with_untouched_fields() {
    Settings cur = island(), want;
    BmsWrite::Request r;
    r.cellUvpMv = 2950;                                   // release is still 2.6 V
    TEST_ASSERT_EQUAL_STRING("cellUvpRelease must be at least 100 mV above cellUvp (set both)", BmsWrite::apply(cur, want, r));
    r = BmsWrite::Request(); r.cellUvpReleaseMv = 2250;  // release 50 mV above the 2.2 V cut-off
    TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
    r = BmsWrite::Request(); r.cellUvpMv = 2950; r.cellUvpReleaseMv = 3200;   // second level 2.0 V is below: fine
    TEST_ASSERT_NULL(BmsWrite::apply(cur, want, r));
    r = proposal(); r.cellUvpHighMv = 2950;              // not below the first level
    TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
    r = BmsWrite::Request(); r.packUvpReleaseCv = 1260;  // above 4 x cell release 2.6 V
    TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
    r = BmsWrite::Request(); r.packUvpCv = 1160;         // release 10.4 V is below
    TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
    r = proposal(); r.cellUvpReleaseMv = 3800;           // not below the cell over voltage level 3.75 V (also above the range)
    TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
}

void test_cell_count_scales_pack_limits() {
    Settings cur = island(), want;
    cur.cells = 8;
    BmsWrite::Request r = proposal();
    r.packUvpCv = 2320; r.packUvpReleaseCv = 2520;
    cur.packUvp = 1760; cur.packUvpRelease = 2080;
    TEST_ASSERT_NULL(BmsWrite::apply(cur, want, r));
    r.packUvpCv = 1160;                                   // 4 cells' worth on an 8 cell pack
    TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, r));
    cur.cells = 0;
    TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, proposal()));
    cur.cells = 33;
    TEST_ASSERT_NOT_NULL(BmsWrite::apply(cur, want, proposal()));
}

void test_changes_list() {
    Settings cur = island(), want;
    BmsWrite::Change c[8];
    BmsWrite::Request r;
    r.cellUvpMv = 2950; r.cellUvpReleaseMv = 3200; r.cellUvpDelayS = 3;
    TEST_ASSERT_NULL(BmsWrite::apply(cur, want, r));
    size_t n = BmsWrite::changes(cur, want, c, 8);
    TEST_ASSERT_EQUAL(3, n);
    TEST_ASSERT_EQUAL_STRING("cellUvp", c[0].name);
    TEST_ASSERT_EQUAL(2200, c[0].from); TEST_ASSERT_EQUAL(2950, c[0].to);
    TEST_ASSERT_EQUAL_STRING("cellUvpDelay", c[2].name);

    char json[400];
    TEST_ASSERT_TRUE(BmsWrite::writeChangesJson(json, sizeof(json), c, n));
    TEST_ASSERT_EQUAL_STRING(
        "[{\"name\":\"cellUvp\",\"unit\":\"V\",\"from\":2.200,\"to\":2.950},"
        "{\"name\":\"cellUvpRelease\",\"unit\":\"V\",\"from\":2.600,\"to\":3.200},"
        "{\"name\":\"cellUvpDelay\",\"unit\":\"s\",\"from\":2,\"to\":3}]", json);
    char text[200];
    BmsWrite::writeChangesText(text, sizeof(text), c, n);
    TEST_ASSERT_EQUAL_STRING("cellUvp 2.200 -> 2.950 V, cellUvpRelease 2.600 -> 3.200 V, cellUvpDelay 2 -> 3 s", text);

    // pack voltages have two decimals
    r = proposal();
    TEST_ASSERT_NULL(BmsWrite::apply(cur, want, r));
    n = BmsWrite::changes(cur, want, c, 8);
    TEST_ASSERT_EQUAL(6, n);
    BmsWrite::writeChangesText(text, sizeof(text), c, n);
    TEST_ASSERT_NOT_NULL(strstr(text, "packUvp 8.80 -> 11.60 V"));
    TEST_ASSERT_NOT_NULL(strstr(text, "packUvpRelease 10.40 -> 12.60 V"));

    // no change, and a too small buffer
    TEST_ASSERT_EQUAL(0, BmsWrite::changes(cur, cur, c, 8));
    TEST_ASSERT_EQUAL(2, BmsWrite::changes(cur, want, c, 2));
    char tiny[12];
    BmsWrite::writeChangesText(tiny, sizeof(tiny), c, 2);
    TEST_ASSERT_EQUAL(11, strlen(tiny));
    TEST_ASSERT_FALSE(BmsWrite::writeChangesJson(tiny, sizeof(tiny), c, 2));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_parse_scaled);
    RUN_TEST(test_parse_whole);
    RUN_TEST(test_proposal_is_accepted);
    RUN_TEST(test_nothing_requested);
    RUN_TEST(test_ranges_of_requested_fields);
    RUN_TEST(test_untouched_field_below_range_is_not_a_problem);
    RUN_TEST(test_relations_with_untouched_fields);
    RUN_TEST(test_cell_count_scales_pack_limits);
    RUN_TEST(test_changes_list);
    return UNITY_END();
}
