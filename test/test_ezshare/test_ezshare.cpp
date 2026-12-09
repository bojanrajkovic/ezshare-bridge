#include <unity.h>

#include <cctype>
#include <functional>
#include <set>

#include "ezshare.h"

using namespace ezshare;

void setUp() {}
void tearDown() {}

// A fake card folder: answers a probe the way /download?fname=<pattern> does, matching
// `*` and `?` case-insensitively against the folder's names.
struct FakeFolder {
    std::set<std::string> names;
    int probes = 0;
    std::string failOn;  // a pattern that gets neither 206 nor 404

    FakeFolder(std::set<std::string> n = {}) : names(std::move(n)) {}

    static bool match(const char* p, const char* s) {
        if (*p == '\0') return *s == '\0';
        if (*p == '*') return match(p + 1, s) || (*s != '\0' && match(p, s + 1));
        if (*s == '\0') return false;
        if (*p != '?' && std::tolower(static_cast<unsigned char>(*p)) != std::tolower(static_cast<unsigned char>(*s)))
            return false;
        return match(p + 1, s + 1);
    }

    ProbeStatus operator()(const std::string& pattern) {
        ++probes;
        if (pattern == failOn) return ProbeStatus::Failed;
        for (const auto& n : names) {
            if (match(pattern.c_str(), n.c_str())) return ProbeStatus::Hit;
        }
        return ProbeStatus::Miss;
    }
};

static const std::vector<std::string_view> kDigits6(6, "0123456789");

static void test_fake_card_matches_wildcards_ignoring_case() {
    FakeFolder card{{"20260221_194046_CSL.crc"}};
    TEST_ASSERT_TRUE(card("20260221_1*") == ProbeStatus::Hit);
    TEST_ASSERT_TRUE(card("20260221_194046_csl.CRC") == ProbeStatus::Hit);
    TEST_ASSERT_TRUE(card("20260221_19404?_CSL.crc") == ProbeStatus::Hit);
    TEST_ASSERT_TRUE(card("20260221_2*") == ProbeStatus::Miss);
}

static void test_expand_finds_every_timestamp() {
    FakeFolder card{{"20260221_194046_CSL.crc", "20260221_194046_EVE.edf", "20260221_194047_BRP.edf",
                     "20260221_231502_PLD.edf", "20260222_031502_SAD.edf", "Journal.dat"}};
    std::vector<std::string> found;
    TEST_ASSERT_TRUE(expand("20260221_", kDigits6, std::ref(card), found));
    TEST_ASSERT_EQUAL_size_t(3, found.size());
    TEST_ASSERT_EQUAL_STRING("20260221_194046", found[0].c_str());
    TEST_ASSERT_EQUAL_STRING("20260221_194047", found[1].c_str());
    TEST_ASSERT_EQUAL_STRING("20260221_231502", found[2].c_str());
}

static void test_expand_prunes_misses() {
    FakeFolder card{{"20260221_194046_CSL.crc"}};
    std::vector<std::string> found;
    TEST_ASSERT_TRUE(expand("20260221_", kDigits6, std::ref(card), found));
    TEST_ASSERT_EQUAL_size_t(1, found.size());
    // One hit per position, ten digits tried at each: no subtree under a miss is probed.
    TEST_ASSERT_EQUAL_INT(60, card.probes);
}

static void test_expand_empty_folder_finds_nothing() {
    FakeFolder card;
    std::vector<std::string> found;
    TEST_ASSERT_TRUE(expand("20260221_", kDigits6, std::ref(card), found));
    TEST_ASSERT_EQUAL_size_t(0, found.size());
    TEST_ASSERT_EQUAL_INT(10, card.probes);
}

static void test_expand_stops_on_probe_failure() {
    FakeFolder card{{"20260221_194046_CSL.crc"}};
    card.failOn = "20260221_19*";
    std::vector<std::string> found;
    TEST_ASSERT_FALSE(expand("20260221_", kDigits6, std::ref(card), found));
}

static void test_expand_after_finds_only_newer_names() {
    FakeFolder card{{"20260221_194046_CSL.edf", "20260221_231502_BRP.edf", "20260221_233000_BRP.edf"}};
    std::vector<std::string> found;
    TEST_ASSERT_TRUE(expand("20260221_", kDigits6, std::ref(card), found, "20260221_231502"));
    TEST_ASSERT_EQUAL_size_t(1, found.size());
    TEST_ASSERT_EQUAL_STRING("20260221_233000", found[0].c_str());
}

static void test_expand_after_nothing_new_is_cheap() {
    FakeFolder card{{"20260221_194046_CSL.edf", "20260221_231502_BRP.edf"}};
    std::vector<std::string> found;
    TEST_ASSERT_TRUE(expand("20260221_", kDigits6, std::ref(card), found, "20260221_231502"));
    TEST_ASSERT_EQUAL_size_t(0, found.size());
    // At most the digits at or above the bound's digit at each of the six positions.
    TEST_ASSERT_LESS_OR_EQUAL_INT(60, card.probes);
}

static void test_expand_after_carries_past_a_nine() {
    FakeFolder card{{"20260221_231509_BRP.edf", "20260221_231510_BRP.edf"}};
    std::vector<std::string> found;
    TEST_ASSERT_TRUE(expand("20260221_", kDigits6, std::ref(card), found, "20260221_231509"));
    TEST_ASSERT_EQUAL_size_t(1, found.size());
    TEST_ASSERT_EQUAL_STRING("20260221_231510", found[0].c_str());
}

static void test_expand_after_a_later_prefix_skips_the_search() {
    FakeFolder card{{"20260221_231502_BRP.edf", "20260222_031502_BRP.edf"}};
    std::vector<std::string> found;
    TEST_ASSERT_TRUE(expand("20260221_", kDigits6, std::ref(card), found, "20260222_031502"));
    TEST_ASSERT_EQUAL_size_t(0, found.size());
    TEST_ASSERT_EQUAL_INT(0, card.probes);
}

static void test_expand_after_an_earlier_prefix_searches_everything() {
    FakeFolder card{{"20260222_011502_BRP.edf", "20260222_031502_BRP.edf"}};
    std::vector<std::string> found;
    TEST_ASSERT_TRUE(expand("20260222_", kDigits6, std::ref(card), found, "20260221_231502"));
    TEST_ASSERT_EQUAL_size_t(2, found.size());
}

static void test_plan_known_night() {
    const auto plan = planKnownNight({"20260221_194046_CSL.edf", "20260221_194046_CSL.crc", "20260221_194046_EVE.edf",
                                      "20260221_194046_EVE.crc", "20260221_194052_BRP.edf", "20260221_194052_BRP.crc",
                                      "20260221_231502_BRP.edf", "20260221_231502_BRP.crc", "20260222_031502_BRP.edf",
                                      "20260222_031502_BRP.crc", "20260222_031503_PLD.edf", "20260222_031503_PLD.crc"});
    TEST_ASSERT_TRUE(plan.has_value());
    // The newest name is on the next day: the night was split at noon.
    TEST_ASSERT_EQUAL_STRING("20260222_031503", plan->after.c_str());
    TEST_ASSERT_EQUAL_size_t(3, plan->recheck.size());
    TEST_ASSERT_EQUAL_STRING("20260221_194046", plan->recheck[0].c_str());  // EVE and CSL grow all night
    // The newest session's files: its BRP starts a second before its PLD and SAD.
    TEST_ASSERT_EQUAL_STRING("20260222_031502", plan->recheck[1].c_str());
    TEST_ASSERT_EQUAL_STRING("20260222_031503", plan->recheck[2].c_str());
}

static void test_plan_known_night_rechecks_the_newest_sessions_brp() {
    const auto plan = planKnownNight({"20260311_180415_CSL.edf", "20260311_180415_EVE.edf", "20260311_180603_BRP.edf",
                                      "20260311_180604_PLD.edf", "20260311_180604_SAD.edf"});
    TEST_ASSERT_TRUE(plan.has_value());
    TEST_ASSERT_EQUAL_STRING("20260311_180604", plan->after.c_str());
    TEST_ASSERT_EQUAL_size_t(3, plan->recheck.size());
    TEST_ASSERT_EQUAL_STRING("20260311_180415", plan->recheck[0].c_str());
    TEST_ASSERT_EQUAL_STRING("20260311_180603", plan->recheck[1].c_str());
    TEST_ASSERT_EQUAL_STRING("20260311_180604", plan->recheck[2].c_str());
}

static void test_plan_known_night_only_eve_and_csl() {
    const auto plan = planKnownNight({"20260221_194046_CSL.edf", "20260221_194046_EVE.edf"});
    TEST_ASSERT_TRUE(plan.has_value());
    TEST_ASSERT_EQUAL_STRING("20260221_194046", plan->after.c_str());
    TEST_ASSERT_EQUAL_size_t(1, plan->recheck.size());
}

static void test_plan_known_night_without_session_files() {
    TEST_ASSERT_FALSE(planKnownNight({}).has_value());
    TEST_ASSERT_FALSE(planKnownNight({"notes.txt", "STR.edf"}).has_value());
}

static void test_plan_known_night_rechecks_gaps() {
    // 230207's BRP.crc never made it (a failed rename leaves the .part), and 231000's PLD.crc is
    // missing outright. Both sessions are re-checked although neither is the newest.
    const auto plan = planKnownNight({"20261120_224500_CSL.edf", "20261120_224500_CSL.crc", "20261120_224500_EVE.edf",
                                      "20261120_224500_EVE.crc", "20261120_230207_BRP.edf",
                                      "20261120_230207_BRP.crc.part", "20261120_231000_PLD.edf",
                                      "20261121_031502_BRP.edf", "20261121_031502_BRP.crc"});
    TEST_ASSERT_TRUE(plan.has_value());
    TEST_ASSERT_EQUAL_STRING("20261121_031502", plan->after.c_str());
    TEST_ASSERT_EQUAL_size_t(4, plan->recheck.size());
    TEST_ASSERT_EQUAL_STRING("20261120_224500", plan->recheck[0].c_str());
    TEST_ASSERT_EQUAL_STRING("20261120_230207", plan->recheck[1].c_str());
    TEST_ASSERT_EQUAL_STRING("20261120_231000", plan->recheck[2].c_str());
    TEST_ASSERT_EQUAL_STRING("20261121_031502", plan->recheck[3].c_str());
}

static void test_settings_stems() {
    const auto stems = settingsStems({"AGL.tgt", "AGL.crc", "ABR.log", "XYZ.tgt", "notes.txt", "AB.tgt", "abc.tgt"});
    TEST_ASSERT_EQUAL_size_t(3, stems.size());
    TEST_ASSERT_EQUAL_STRING("ABR", stems[0].c_str());
    TEST_ASSERT_EQUAL_STRING("AGL", stems[1].c_str());
    TEST_ASSERT_EQUAL_STRING("XYZ", stems[2].c_str());
    TEST_ASSERT_EQUAL_size_t(0, settingsStems({}).size());
}

static void test_expand_settings_stems() {
    FakeFolder card{{"AGL.tgt", "AGL.crc", "ABR.log", "XYZ.tgt"}};
    std::vector<std::string> found;
    TEST_ASSERT_TRUE(expand("", std::vector<std::string_view>(3, kLetters), std::ref(card), found));
    TEST_ASSERT_EQUAL_size_t(3, found.size());
    TEST_ASSERT_EQUAL_STRING("ABR", found[0].c_str());
    TEST_ASSERT_EQUAL_STRING("AGL", found[1].c_str());
    TEST_ASSERT_EQUAL_STRING("XYZ", found[2].c_str());
}

static void test_time_alphabets_split_at_noon() {
    // Sessions dated with the folder's date start after noon; those with the next date, before.
    FakeFolder card{{"20260221_120000_EVE.edf", "20260221_235959_EVE.edf", "20260222_000000_EVE.edf",
                     "20260222_115959_EVE.edf"}};
    std::vector<std::string> found;
    TEST_ASSERT_TRUE(expand("20260221_", timeAlphabets(false), std::ref(card), found));
    TEST_ASSERT_TRUE(expand("20260222_", timeAlphabets(true), std::ref(card), found));
    TEST_ASSERT_EQUAL_size_t(4, found.size());
}

static void test_add_days_crosses_month_year_and_leap_day() {
    TEST_ASSERT_EQUAL_STRING("20270101", folderName(addDays(Date{2026, 12, 31}, 1)).c_str());
    TEST_ASSERT_EQUAL_STRING("20240229", folderName(addDays(Date{2024, 2, 28}, 1)).c_str());
    TEST_ASSERT_EQUAL_STRING("20240301", folderName(addDays(Date{2024, 2, 29}, 1)).c_str());
    TEST_ASSERT_EQUAL_STRING("20260131", folderName(addDays(Date{2026, 2, 1}, -1)).c_str());
}

static void test_days_between() {
    TEST_ASSERT_EQUAL_INT(7, daysBetween(Date{2026, 11, 12}, Date{2026, 11, 19}));
    TEST_ASSERT_EQUAL_INT(-1, daysBetween(Date{2027, 1, 1}, Date{2026, 12, 31}));
}

static void test_edf_start_date() {
    auto d = parseEdfStartDate("21.02.26");
    TEST_ASSERT_TRUE(d.has_value());
    TEST_ASSERT_EQUAL_STRING("20260221", folderName(*d).c_str());
    TEST_ASSERT_FALSE(parseEdfStartDate("21.13.26").has_value());
    TEST_ASSERT_FALSE(parseEdfStartDate("21-02-26").has_value());
    TEST_ASSERT_FALSE(parseEdfStartDate("21.02.2").has_value());
}

static void test_dav_response() {
    TEST_ASSERT_EQUAL_STRING(
        "<D:response><D:href>/files/DATALOG/</D:href><D:propstat><D:prop>"
        "<D:resourcetype><D:collection/></D:resourcetype></D:prop>"
        "<D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>\n",
        davResponse("/files/DATALOG/", true, 0, "").c_str());
    TEST_ASSERT_EQUAL_STRING(
        "<D:response><D:href>/files/STR.edf</D:href><D:propstat><D:prop>"
        "<D:resourcetype/><D:getcontentlength>107320</D:getcontentlength>"
        "<D:getlastmodified>Fri, 20 Nov 2026 17:38:31 GMT</D:getlastmodified></D:prop>"
        "<D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>\n",
        davResponse("/files/STR.edf", false, 107320, "Fri, 20 Nov 2026 17:38:31 GMT").c_str());
}

static void test_requested_range() {
    const auto open = requestedRange("bytes=100-", 1000);
    TEST_ASSERT_TRUE(open.has_value());
    TEST_ASSERT_EQUAL_UINT32(100, open->first);
    TEST_ASSERT_EQUAL_UINT32(999, open->last);
    const auto closed = requestedRange("bytes=0-7", 4);  // past the end: clamped to the file
    TEST_ASSERT_TRUE(closed.has_value());
    TEST_ASSERT_EQUAL_UINT32(3, closed->last);
    TEST_ASSERT_FALSE(requestedRange("", 1000).has_value());
    TEST_ASSERT_FALSE(requestedRange("bytes=1000-", 1000).has_value());  // starts past the end
    TEST_ASSERT_FALSE(requestedRange("bytes=-500", 1000).has_value());   // suffix ranges aren't supported
    TEST_ASSERT_FALSE(requestedRange("bytes=0-1,5-9", 1000).has_value());
    TEST_ASSERT_FALSE(requestedRange("bytes=9-3", 1000).has_value());
    TEST_ASSERT_FALSE(requestedRange("items=0-1", 1000).has_value());
}

static void test_content_range_total() {
    TEST_ASSERT_EQUAL_UINT64(4190420, contentRangeTotal("bytes 236-243/4190420").value());
    TEST_ASSERT_EQUAL_UINT64(4, contentRangeTotal("bytes 0-3/4").value());
    TEST_ASSERT_FALSE(contentRangeTotal("bytes 0-3/*").has_value());
    TEST_ASSERT_FALSE(contentRangeTotal("").has_value());
    TEST_ASSERT_FALSE(contentRangeTotal("bytes 0-3/12x").has_value());
}

static void test_signature_ranges() {
    TEST_ASSERT_EQUAL_UINT32(236, signatureRange("STR.edf").first);
    TEST_ASSERT_EQUAL_UINT32(243, signatureRange("20260221_194046_BRP.edf").last);
    TEST_ASSERT_EQUAL_UINT32(0, signatureRange("AGL.crc").first);
    TEST_ASSERT_EQUAL_UINT32(7, signatureRange("AGL.crc").last);
    TEST_ASSERT_EQUAL_UINT32(0, signatureRange("AGL.tgt").last);
    TEST_ASSERT_EQUAL_UINT32(0, signatureRange("ABR.log").last);
    TEST_ASSERT_FALSE(sendsRange("AGL.crc"));
    TEST_ASSERT_FALSE(sendsRange("20260221_194046_BRP.crc"));
    TEST_ASSERT_TRUE(sendsRange("STR.edf"));
    TEST_ASSERT_TRUE(sendsRange("AGL.tgt"));
    TEST_ASSERT_TRUE(sendsRange("*"));
    TEST_ASSERT_TRUE(keepsSignatureBytes("STR.edf"));
    TEST_ASSERT_TRUE(keepsSignatureBytes("STR.crc"));
    TEST_ASSERT_FALSE(keepsSignatureBytes("Identification.tgt"));
    TEST_ASSERT_FALSE(keepsSignatureBytes("ABR.log"));
}

static void test_crc_companions() {
    TEST_ASSERT_EQUAL_STRING("STR.crc", crcCompanion("STR.edf").c_str());
    TEST_ASSERT_EQUAL_STRING("AGL.crc", crcCompanion("AGL.tgt").c_str());
    TEST_ASSERT_EQUAL_STRING("", crcCompanion("ABR.log").c_str());
    TEST_ASSERT_EQUAL_STRING("", crcCompanion("AGL.crc").c_str());
}

static void test_downloads_missing_or_changed_files() {
    const Signature edf{4190420, "     123"};
    TEST_ASSERT_TRUE(needsDownload(std::nullopt, edf, false));
    TEST_ASSERT_FALSE(needsDownload(edf, edf, false));
    TEST_ASSERT_TRUE(needsDownload(Signature{4190420, "     122"}, edf, false));
    TEST_ASSERT_TRUE(needsDownload(Signature{4190000, "     123"}, edf, false));
}

static void test_downloads_when_companion_changed() {
    const Signature tgt{812, ""};
    TEST_ASSERT_TRUE(needsDownload(tgt, tgt, true));
}

static void test_lists_folders_inside_lookback() {
    Date today{2026, 11, 19};
    TEST_ASSERT_TRUE(shouldListDatalogFolder("20261119", today, 7, true));
    TEST_ASSERT_TRUE(shouldListDatalogFolder("20261112", today, 7, true));
    TEST_ASSERT_FALSE(shouldListDatalogFolder("20261111", today, 7, true));
}

static void test_lookback_crosses_month_and_year() {
    TEST_ASSERT_TRUE(shouldListDatalogFolder("20261228", Date{2027, 1, 3}, 7, true));
    TEST_ASSERT_FALSE(shouldListDatalogFolder("20261226", Date{2027, 1, 3}, 7, true));
}

static void test_lists_old_folders_never_copied() {
    TEST_ASSERT_TRUE(shouldListDatalogFolder("20260301", Date{2026, 11, 19}, 7, false));
}

static void test_never_lists_non_date_folders() {
    TEST_ASSERT_FALSE(shouldListDatalogFolder("..", Date{2026, 11, 19}, 7, false));
    TEST_ASSERT_FALSE(shouldListDatalogFolder("2026111", Date{2026, 11, 19}, 7, false));
    TEST_ASSERT_FALSE(shouldListDatalogFolder("2026111X", Date{2026, 11, 19}, 7, false));
    TEST_ASSERT_FALSE(shouldListDatalogFolder("20261340", Date{2026, 11, 19}, 7, false));
}

static void test_safe_names() {
    TEST_ASSERT_TRUE(isSafeName("20261118_120004_EVE.edf"));
    TEST_ASSERT_TRUE(isSafeName("STR.edf"));
    TEST_ASSERT_FALSE(isSafeName(""));
    TEST_ASSERT_FALSE(isSafeName("."));
    TEST_ASSERT_FALSE(isSafeName(".."));
    TEST_ASSERT_FALSE(isSafeName("a/b"));
    TEST_ASSERT_FALSE(isSafeName("a\\b"));
    TEST_ASSERT_FALSE(isSafeName("x.part"));
    TEST_ASSERT_FALSE(isSafeName(std::string("a\nb")));
}

static void test_json_escape() {
    TEST_ASSERT_EQUAL_STRING("plain", jsonEscape("plain").c_str());
    TEST_ASSERT_EQUAL_STRING("a\\\"b\\\\c", jsonEscape("a\"b\\c").c_str());
    TEST_ASSERT_EQUAL_STRING("x\\ny\\rz\\t", jsonEscape("x\ny\rz\t").c_str());
    TEST_ASSERT_EQUAL_STRING("\\u0001", jsonEscape(std::string(1, '\x01')).c_str());
    TEST_ASSERT_EQUAL_STRING("<a href=\\\"x\\\">", jsonEscape("<a href=\"x\">").c_str());
}

static void test_window() {
    TEST_ASSERT_TRUE(inWindow(9, 9, 18));
    TEST_ASSERT_TRUE(inWindow(17, 9, 18));
    TEST_ASSERT_FALSE(inWindow(18, 9, 18));
    TEST_ASSERT_FALSE(inWindow(8, 9, 18));
    TEST_ASSERT_TRUE(inWindow(23, 22, 6));
    TEST_ASSERT_TRUE(inWindow(2, 22, 6));
    TEST_ASSERT_FALSE(inWindow(12, 22, 6));
    TEST_ASSERT_TRUE(inWindow(3, 0, 0));
}

static void test_fat_time() {
    // 2026-12-09 14:37:58, packed as FAT stores it: seconds in 2 s steps, years from 1980.
    const std::tm t = fatTime((46 << 9) | (12 << 5) | 9, (14 << 11) | (37 << 5) | 29);
    TEST_ASSERT_EQUAL(126, t.tm_year);
    TEST_ASSERT_EQUAL(11, t.tm_mon);
    TEST_ASSERT_EQUAL(9, t.tm_mday);
    TEST_ASSERT_EQUAL(14, t.tm_hour);
    TEST_ASSERT_EQUAL(37, t.tm_min);
    TEST_ASSERT_EQUAL(58, t.tm_sec);
    TEST_ASSERT_EQUAL(-1, t.tm_isdst);  // FAT stores local time without a DST flag, so mktime() decides
}

static void test_parse_folder_name() {
    const auto d = parseFolderName("20261119");
    TEST_ASSERT_TRUE(d.has_value());
    TEST_ASSERT_EQUAL_INT(2026, d->year);
    TEST_ASSERT_EQUAL_INT(11, d->month);
    TEST_ASSERT_EQUAL_INT(19, d->day);
    TEST_ASSERT_FALSE(parseFolderName("2026111").has_value());
    TEST_ASSERT_FALSE(parseFolderName("20261340").has_value());
    TEST_ASSERT_FALSE(parseFolderName("").has_value());
}

static void test_backfill_floor() {
    const Date lookbackStart{2026, 11, 13};
    // No card start date: only the lookback window.
    TEST_ASSERT_EQUAL_STRING("20261113", folderName(backfillFloor(lookbackStart, std::nullopt, std::nullopt)).c_str());
    // First pass: back to the card's first day.
    TEST_ASSERT_EQUAL_STRING("20250911",
                             folderName(backfillFloor(lookbackStart, Date{2025, 9, 11}, std::nullopt)).c_str());
    // Everything through 2026-11-11 already checked: start the day after.
    TEST_ASSERT_EQUAL_STRING(
        "20261112", folderName(backfillFloor(lookbackStart, Date{2025, 9, 11}, Date{2026, 11, 11})).c_str());
    // Checked past the window's start: never later than the window.
    TEST_ASSERT_EQUAL_STRING(
        "20261113", folderName(backfillFloor(lookbackStart, Date{2025, 9, 11}, Date{2026, 11, 18})).c_str());
    // A card that starts after the checked date: the card's start wins.
    TEST_ASSERT_EQUAL_STRING(
        "20261101", folderName(backfillFloor(lookbackStart, Date{2026, 11, 1}, Date{2026, 10, 1})).c_str());
    // A card that starts inside the window: the window's start.
    TEST_ASSERT_EQUAL_STRING("20261113",
                             folderName(backfillFloor(lookbackStart, Date{2026, 11, 15}, std::nullopt)).c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_fake_card_matches_wildcards_ignoring_case);
    RUN_TEST(test_expand_finds_every_timestamp);
    RUN_TEST(test_expand_prunes_misses);
    RUN_TEST(test_expand_empty_folder_finds_nothing);
    RUN_TEST(test_expand_stops_on_probe_failure);
    RUN_TEST(test_expand_settings_stems);
    RUN_TEST(test_expand_after_finds_only_newer_names);
    RUN_TEST(test_expand_after_nothing_new_is_cheap);
    RUN_TEST(test_expand_after_carries_past_a_nine);
    RUN_TEST(test_expand_after_a_later_prefix_skips_the_search);
    RUN_TEST(test_expand_after_an_earlier_prefix_searches_everything);
    RUN_TEST(test_plan_known_night);
    RUN_TEST(test_plan_known_night_rechecks_the_newest_sessions_brp);
    RUN_TEST(test_plan_known_night_only_eve_and_csl);
    RUN_TEST(test_plan_known_night_without_session_files);
    RUN_TEST(test_plan_known_night_rechecks_gaps);
    RUN_TEST(test_settings_stems);
    RUN_TEST(test_time_alphabets_split_at_noon);
    RUN_TEST(test_add_days_crosses_month_year_and_leap_day);
    RUN_TEST(test_days_between);
    RUN_TEST(test_edf_start_date);
    RUN_TEST(test_content_range_total);
    RUN_TEST(test_requested_range);
    RUN_TEST(test_dav_response);
    RUN_TEST(test_signature_ranges);
    RUN_TEST(test_crc_companions);
    RUN_TEST(test_downloads_missing_or_changed_files);
    RUN_TEST(test_downloads_when_companion_changed);
    RUN_TEST(test_lists_folders_inside_lookback);
    RUN_TEST(test_lookback_crosses_month_and_year);
    RUN_TEST(test_lists_old_folders_never_copied);
    RUN_TEST(test_never_lists_non_date_folders);
    RUN_TEST(test_safe_names);
    RUN_TEST(test_json_escape);
    RUN_TEST(test_window);
    RUN_TEST(test_fat_time);
    RUN_TEST(test_parse_folder_name);
    RUN_TEST(test_backfill_floor);
    return UNITY_END();
}
