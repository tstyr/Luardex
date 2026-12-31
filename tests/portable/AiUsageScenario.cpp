// The AI usage samples: what they take from a log or a quota file, the sums of the last 5 hours and 7 days, the
// words they show, and which files they open. Every line and every file here is made up for the test.
#include "../../samples/plugins/ai-usage/ai_usage.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

namespace {
using namespace aiusage;
namespace fs = std::filesystem;

void require(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "ai-usage: %s\n", message);
    std::exit(1);
}

constexpr Seconds newYear = 1767225600; // 2026-01-01T00:00:00Z

// A line as Claude Code writes one for an answer, with a text that looks like what is counted.
std::string claudeLine(std::string_view time, std::string_view request, std::string_view message, int input, int output,
    int cacheRead = 0, int cacheWrite = 0) {
    return R"({"parentUuid":null,"type":"assistant","timestamp":")" + std::string(time) + R"(","requestId":")" +
        std::string(request) + R"(","message":{"id":")" + std::string(message) +
        R"(","role":"assistant","content":[{"type":"text","text":"SYNTHETIC-BODY \"input_tokens\":999 {\"usage\":{\"output_tokens\":888}} \\ \u00e9"}],"usage":{"input_tokens":)" +
        std::to_string(input) + R"(,"cache_creation_input_tokens":)" + std::to_string(cacheWrite) +
        R"(,"cache_read_input_tokens":)" + std::to_string(cacheRead) + R"(,"output_tokens":)" + std::to_string(output) +
        R"(,"cache_creation":{"ephemeral_5m_input_tokens":777},"service_tier":"standard"}}})";
}

std::string timeText(Seconds at) {
    const Seconds days = at / day;
    // Only for times of this test: from 1970, by counting days forward.
    int year = 1970;
    Seconds left = days;
    for (;;) {
        const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
        const int length = leap ? 366 : 365;
        if (left < length) break;
        left -= length;
        ++year;
    }
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    const int lengths[]{31, leap ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int month = 0;
    while (left >= lengths[month]) left -= lengths[month++];
    char text[40]{};
    std::snprintf(text, sizeof text, "%04d-%02d-%02dT%02d:%02d:%02d.000Z", year, month + 1, static_cast<int>(left) + 1,
        static_cast<int>(at % day / hour), static_cast<int>(at % hour / minute), static_cast<int>(at % minute));
    return text;
}

void checkTime() {
    require(parseTime("2026-01-01T00:00:00Z") == newYear, "a time in UTC");
    require(parseTime("2026-01-01T09:00:00+09:00") == newYear && parseTime("2025-12-31T19:00:00-0500") == newYear &&
        parseTime("2026-01-01T01:00:00+01") == newYear, "a time with an offset");
    require(parseTime("2026-01-01T00:00:00.123456Z") == newYear && parseTime("2026-01-01 00:00:00z") == newYear,
        "fractions of a second and a space");
    require(parseTime("1970-01-01T00:00:00Z") == 0 && parseTime("2024-02-29T00:00:00Z") == 1709164800,
        "the first second and a leap day");
    require(timeText(newYear) == "2026-01-01T00:00:00.000Z" && parseTime(timeText(newYear + 3 * day + 4000)) == newYear + 3 * day + 4000,
        "the times this test writes");
    for (const char* text : {"", "2026-01-01", "2026-01-01T00:00:00", "2026-02-29T00:00:00Z", "2026-13-01T00:00:00Z",
             "2026-00-10T00:00:00Z", "2026-01-32T00:00:00Z", "2026-01-01T24:00:00Z", "2026-01-01T00:60:00Z",
             "2026-01-01T00:00:61Z", "2026-01-01T00:00:00.Z", "2026-01-01T00:00:00+25:00", "2026-01-01T00:00:00+09:60",
             "2026-01-01T00:00:00Zjunk", "1969-12-31T23:59:59Z", "1970-01-01T00:00:00+01:00", "0000-01-01T00:00:00Z",
             "2026/01/01T00:00:00Z", "20260101T000000Z+++++++", "99999999999999999999999999999999999999Z",
             "2026-01-01T00:00:00+", "2026-01-01T00:00:00+0", "2026-01-01T00:00:00+09:0", "-026-01-01T00:00:00Z"})
        require(!parseTime(text), text);
}

void checkWalk() {
    // Texts are only handed out under a known name, short and without escapes: never what was said.
    std::vector<std::string> texts;
    std::vector<double> numbers;
    const auto collect = [&](const Path&, const Scalar& scalar) {
        if (scalar.isNumber) numbers.push_back(scalar.number);
        else texts.emplace_back(scalar.text);
    };
    const std::string longName(textLimit + 1, 'n');
    const std::string line = R"({"timestamp":"T","content":"PROMPT-TEXT","text":"PROMPT-TEXT","message":{"id":"m1","content":[{"text":"PROMPT-TEXT","id":"escaped\n"}],"name":")" +
        longName + R"(","usage":{"input_tokens":12,"output_tokens":3.5e1,"ignored":7}},"other":{"deep":[1,2,{"name":"kept"}]}})";
    require(walk(line, collect), "a line of JSON is read");
    require(texts == std::vector<std::string>{"T", "m1", "kept"}, "only short texts under known names are handed out");
    require(numbers == std::vector<double>{12, 35}, "numbers under known names");
    for (const auto& text : texts) require(text.find("PROMPT") == std::string::npos, "no text of a message");

    const auto reads = [](std::string_view json) { return walk(json, [](const Path&, const Scalar&) {}); };
    for (const char* json : {"{}", "[]", " { \"a\" : [ 1 , -2.5e-3 , true , false , null , \"x\\u00e9\\n\" ] } ", "0", "\"a\"",
             "{\"a\":1e999}", "{\"a\":{\"b\":{\"c\":[[[]]]}}}"})
        require(reads(json), json);
    for (const char* json : {"", "{", "}", "{\"a\"}", "{\"a\":}", "{\"a\":1,}", "[1,]", "{a:1}", "{\"a\":01}", "{\"a\":1.}",
             "{\"a\":-}", "{\"a\":1e}", "{\"a\":\"x}", "{\"a\":\"\\q\"}", "{\"a\":\"\\u12\"}", "{\"a\":tru}", "{\"a\":1} x",
             "{\"a\":\"line\nbreak\"}", "{\"a\":1}{\"b\":2}", "nul", "[1 2]", "{\"a\":\"\\"})
        require(!reads(json), json);
    require(!reads(std::string(nestingLimit + 2, '[') + std::string(nestingLimit + 2, ']')) &&
        reads(std::string(nestingLimit + 1, '[') + std::string(nestingLimit + 1, ']')), "nesting has a limit");
    // Below the depth that names are followed to, a known name tells nothing.
    std::string deep;
    for (int i = 0; i < pathDepth; ++i) deep += "{\"usage\":";
    deep += "{\"input_tokens\":5}";
    deep += std::string(pathDepth, '}');
    numbers.clear();
    require(walk(deep, collect) && numbers.empty(), "names are followed to a fixed depth");
}

void checkClaude() {
    const auto sample = readLine(claudeLine("2026-01-01T00:00:00.000Z", "req_1", "msg_1", 4, 50, 200, 100), Dialect::claude);
    require(sample && sample->at == newYear && sample->tokens == Tokens{4, 50, 200, 100} && sample->id && !sample->limits,
        "the usage of an answer");
    require(sample->tokens.counted() == 54 && sample->tokens.cached() == 300, "what is held against a limit");
    // The same message in two lines has one id; another message or request has another.
    const auto again = readLine(claudeLine("2026-01-01T00:00:01.000Z", "req_1", "msg_1", 4, 60), Dialect::claude);
    const auto other = readLine(claudeLine("2026-01-01T00:00:01.000Z", "req_2", "msg_1", 4, 60), Dialect::claude);
    require(again && other && again->id == sample->id && other->id != sample->id, "the id of a message");
    require(readLine(R"({"message":{"id":"m","usage":{"output_tokens":1}},"requestId":"r","timestamp":"2026-01-01T00:00:00Z"})",
        Dialect::claude)->id == readLine(R"({"timestamp":"2026-01-01T00:00:00Z","requestId":"r","message":{"usage":{"output_tokens":1},"id":"m"}})",
        Dialect::claude)->id, "the id does not depend on the order of the keys");

    // Usage that stands elsewhere is not an answer's: the result of a tool, or a text that quotes one.
    for (const char* line : {
             R"({"type":"user","timestamp":"2026-01-01T00:00:00Z","toolUseResult":{"usage":{"input_tokens":5,"output_tokens":6}}})",
             R"({"type":"user","timestamp":"2026-01-01T00:00:00Z","message":{"content":[{"usage":{"input_tokens":5}}]}})",
             R"({"type":"user","timestamp":"2026-01-01T00:00:00Z","message":{"content":"\"usage\":{\"input_tokens\":5} tokens"}})",
             R"({"type":"assistant","message":{"usage":{"input_tokens":5,"output_tokens":6}}})",
             R"({"type":"assistant","timestamp":"yesterday","message":{"usage":{"input_tokens":5,"output_tokens":6}}})",
             R"({"type":"assistant","timestamp":1767225600,"message":{"usage":{"input_tokens":5,"output_tokens":6}}})",
             R"({"type":"assistant","timestamp":"2026-01-01T00:00:00Z","message":{"usage":{"input_tokens":5,"output_tokens":6}})",
             R"({"type":"assistant","timestamp":"2026-01-01T00:00:00Z","message":{"usage":{"input_tokens":0,"output_tokens":0}}})",
             R"({"type":"assistant","timestamp":"2026-01-01T00:00:00Z","message":{"usage":{"input_tokens":"5","output_tokens":null}}})",
             R"({"type":"assistant","timestamp":"2026-01-01T00:00:00Z","message":{"usage":{"input_tokens":-5,"output_tokens":1e999}}})",
             "not json with tokens", "", "{\"tokens\":"})
        require(!readLine(line, Dialect::claude), line);
    // A count that cannot be one is left out; the rest of the line stands.
    const auto partly = readLine(
        R"({"timestamp":"2026-01-01T00:00:00Z","message":{"usage":{"input_tokens":-1,"output_tokens":7,"cache_read_input_tokens":1e300}}})",
        Dialect::claude);
    require(partly && partly->tokens == Tokens{0, 7, 0, 0} && partly->id == 0, "an impossible count is left out");
}

void checkCodex() {
    const auto sample = readLine(
        R"({"timestamp":"2026-01-01T00:00:00.000Z","type":"event_msg","payload":{"type":"token_count","info":{"total_token_usage":{"input_tokens":90000,"cached_input_tokens":80000,"output_tokens":7000,"total_tokens":97000},"last_token_usage":{"input_tokens":1000,"cached_input_tokens":600,"output_tokens":50,"reasoning_output_tokens":20,"total_tokens":1050},"model_context_window":272000},"rate_limits":{"primary":{"used_percent":42.5,"window_minutes":300,"resets_at":1767236400},"secondary":{"used_percent":7,"window_minutes":10080,"resets_at":"2026-01-06T00:00:00Z"}}}})",
        Dialect::codex);
    require(sample && sample->at == newYear && sample->tokens == Tokens{400, 50, 600, 0}, "the tokens of the last turn only");
    require(sample->limits && sample->limits->seen == newYear && sample->limits->primary.usedPercent == 42.5 &&
        sample->limits->primary.resetsAt == newYear + 3 * hour && sample->limits->primary.windowMinutes == 300 &&
        sample->limits->secondary.usedPercent == 7 && sample->limits->secondary.resetsAt == newYear + 5 * day,
        "the limits Codex records");
    // An older log gives the seconds until the reset, counted from the line.
    const auto relative = readLine(
        R"({"timestamp":"2026-01-01T00:00:00Z","payload":{"rate_limits":{"primary":{"used_percent":3,"resets_in_seconds":120},"secondary":{"used_percent":4,"resets_at":1767225660000}}}})",
        Dialect::codex);
    require(relative && !relative->tokens.any() && relative->limits->primary.resetsAt == newYear + 120 &&
        relative->limits->secondary.resetsAt == newYear + 60, "a reset in seconds from the line, and one in milliseconds");
    for (const char* line : {
             R"({"timestamp":"2026-01-01T00:00:00Z","payload":{"type":"user_message","message":"rate_limits and last_token_usage tokens"}})",
             R"({"payload":{"rate_limits":{"primary":{"used_percent":3}}}})",
             R"({"timestamp":"2026-01-01T00:00:00Z","payload":{"rate_limits":{"primary":{"used_percent":-3,"resets_at":"soon"}}}})",
             R"({"timestamp":"2026-01-01T00:00:00Z","payload":{"rate_limits":{"primary":{"used_percent":"3"}}}})",
             R"({"timestamp":"2026-01-01T00:00:00Z","payload":{"info":{"total_token_usage":{"input_tokens":9,"output_tokens":9}}}})"})
        require(!readLine(line, Dialect::codex), line);
    // Cached tokens beyond the input cannot be: nothing goes below zero.
    const auto odd = readLine(
        R"({"timestamp":"2026-01-01T00:00:00Z","payload":{"info":{"last_token_usage":{"input_tokens":10,"cached_input_tokens":25,"output_tokens":1}}}})",
        Dialect::codex);
    require(odd && odd->tokens == Tokens{0, 1, 10, 0}, "more cached than input");
}

void checkWindows() {
    const Seconds now = newYear;
    const auto at = [&](Seconds ago, std::uint64_t output, std::uint64_t id = 0) { return Event{now - ago, {0, output, 0, 0}, id}; };
    const std::vector<Event> events{at(0, 1), at(fiveHours - 1, 2), at(fiveHours, 4), at(fiveHours + 1, 8), at(sevenDays - 1, 16),
        at(sevenDays, 32), at(sevenDays + day, 64), at(-clockSkew, 128), at(-clockSkew - 1, 256)};
    const auto recent = sumWindow(events, now, fiveHours), week = sumWindow(events, now, sevenDays);
    require(recent.tokens.output == 1 + 2 + 128 && recent.events == 3 && recent.oldest == now - fiveHours + 1,
        "the last 5 hours end where an event is exactly that old");
    require(week.tokens.output == 1 + 2 + 4 + 8 + 16 + 128 && week.events == 6 && week.oldest == now - sevenDays + 1,
        "the last 7 days");
    require(sumWindow({}, now, fiveHours) == WindowSum{}, "nothing to sum");

    const auto once = distinct({at(1, 5, 7), at(2, 9, 7), at(3, 6, 7), at(4, 1, 0), at(5, 1, 0), at(6, 2, 8)});
    require(once.size() == 4 && once[0].tokens.output == 9 && sumWindow(once, now, fiveHours).tokens.output == 9 + 1 + 1 + 2,
        "a message that stands in several lines is counted once, with its largest count");
}

void checkWords() {
    require(percentText(std::nullopt) == L"--%" && percentText(std::nan("")) == L"--%", "an unknown share");
    require(percentText(0.0) == L"0%" && percentText(0.4) == L"0%" && percentText(41.5) == L"42%" && percentText(100.0) == L"100%" &&
        percentText(250.0) == L"100%" && percentText(-3.0) == L"0%", "a share is rounded and kept between 0 and 100");
    require(share(std::nullopt) == 0 && share(50.0) == 0.5 && share(1e9) == 1, "the length of a bar");
    require(!percentOf(5, 0) && percentOf(5, 20) == 25.0, "a share of a limit");

    require(thresholdColor(std::nullopt).empty() && thresholdColor(0.0).empty() && thresholdColor(74.4).empty(),
        "below 75% the colour of the theme");
    require(thresholdColor(74.5) == warningColor && thresholdColor(75.0) == L"#E5A93C" && thresholdColor(89.4) == warningColor,
        "amber from 75%");
    require(thresholdColor(89.5) == dangerColor && thresholdColor(90.0) == L"#E05A5A" && thresholdColor(500.0) == dangerColor,
        "coral from 90%");
    require(thresholdTone(10.0).empty() && thresholdTone(80.0) == L"warning" && thresholdTone(95.0) == L"danger", "the tone of a badge");
    require(pill(std::nullopt) == Pill{L"--%", L""} && pill(91.0) == Pill{L"91%", L"#E05A5A"}, "the button on the top bar");

    require(countdownText(-5) == L"まもなく" && countdownText(0) == L"まもなく" && countdownText(59) == L"まもなく", "soon");
    require(countdownText(60) == L"1分" && countdownText(14 * minute + 59) == L"14分", "minutes");
    require(countdownText(2 * hour + 14 * minute) == L"2時間14分" && countdownText(2 * hour) == L"2時間", "hours");
    require(countdownText(3 * day + 5 * hour + 59 * minute) == L"3日5時間" && countdownText(day) == L"1日", "days");
    require(countdownText(INT64_MAX) == L"9999日以上", "a time beyond reason");

    require(compactCount(0) == L"0" && compactCount(999) == L"999" && compactCount(1000) == L"1K" && compactCount(1234) == L"1.2K" &&
        compactCount(9999) == L"9.9K" && compactCount(12345) == L"12K" && compactCount(999999) == L"999K" &&
        compactCount(3400000) == L"3.4M" && compactCount(5600000000ull) == L"5.6B" && compactCount(UINT64_MAX) == L"18446744073B",
        "a count in a few characters");
    require(tokensText({1200, 34, 0, 0}) == L"入力 1.2K・出力 34" && tokensText({1, 2, 3000, 4000}) == L"入力 1・出力 2・キャッシュ 7K",
        "the tokens of a window");
}

void checkQuota() {
    const auto quota = parseQuota(
        "\xEF\xBB\xBF{\n  \"usedPercent\": 42.5,\n  \"secondaryUsedPercent\": 12,\n  \"usedTokens\": 1200,\n  \"limitTokens\": 5000,\n"
        "  \"resetAt\": \"2026-01-01T05:00:00Z\",\n  \"secondaryResetAt\": 1767830400,\n  \"sessions\": 3,\n  \"note\": \"SYNTHETIC-NOTE\",\n"
        "  \"models\": [{\"name\": \"  \xE3\x83\xA2\xE3\x83\x87\xE3\x83\xAB A\", \"usedPercent\": 30, \"resetAt\": 1767232800000},\n"
        "    {\"name\": \"no share\"}, {\"usedPercent\": 80}, {\"name\": \"d\", \"usedPercent\": 1}, {\"name\": \"fifth\", \"usedPercent\": 99}]\n}\n");
    require(quota && quota->primary == Gauge{42.5, newYear + fiveHours} && quota->secondary == Gauge{12.0, newYear + sevenDays} &&
        quota->usedTokens == 1200u && quota->limitTokens == 5000u && quota->sessions == 3u, "a quota file");
    require(quota->models.size() == 3 && quota->models[0] == ModelGauge{L"\u30E2\u30C7\u30EB A", {30.0, newYear + 2 * hour}} &&
        quota->models[1] == ModelGauge{L"", {80.0, std::nullopt}} && quota->models[2].name == L"d",
        "the models of a quota file: at most four, and only those with a share");
    for (const char* json : {"", "{}", "[]", "{\"usedPercent\":\"42\"}", "{\"usedPercent\":-1}", "{\"usedPercent\":1e9}",
             "{\"usedPercent\":42", "{\"note\":\"usedPercent 42\"}", "{\"nested\":{\"usedPercent\":42}}", "{\"resetAt\":\"2026-01-01T05:00:00Z\"}",
             "{\"models\":[{\"name\":\"only a name\"}]}"})
        require(!parseQuota(json), json);
    require(parseQuota("{\"usedTokens\":10}")->usedTokens == 10u && parseQuota("{\"models\":[{\"usedPercent\":5}]}")->models.size() == 1,
        "a part of the keys is enough");

    require(shownName("plain") == L"plain" && shownName("a\x01\x7F" "b\xE2\x80\x8B" "c") == L"abc" && shownName("\xFF\xFE").empty() &&
        shownName("\xE3\x83") .empty() && shownName("\xF0\x9F\x98\x80x") == L"x" && shownName(std::string(100, 'x')).size() == modelNameUnits,
        "the name of a model is cleaned and cut");

    const auto bundle = parseQuotaBundle(
        "\xEF\xBB\xBF{\n"
        "  \"claude\": {\"usedPercent\": 42, \"secondaryUsedPercent\": 76},\n"
        "  \"codex\": {\"usedPercent\": 91, \"secondaryUsedPercent\": 12},\n"
        "  \"antigravity\": {\"usedPercent\": 76, \"sessions\": 3, \"models\": [{\"name\": \"A\", \"usedPercent\": 30}]}\n"
        "}");
    require(bundle && bundle->claude && bundle->claude->primary.usedPercent == 42.0 &&
        bundle->claude->secondary.usedPercent == 76.0 && bundle->codex && bundle->codex->primary.usedPercent == 91.0 &&
        bundle->codex->secondary.usedPercent == 12.0 && bundle->antigravity &&
        bundle->antigravity->primary.usedPercent == 76.0 && bundle->antigravity->sessions == 3u &&
        bundle->antigravity->models.size() == 1 && bundle->antigravity->models[0].name == L"A",
        "a multi-service quota bundle");

    const auto onlyClaude = parseQuotaBundle("{\"claude\":{\"usedPercent\":15},\"codex\":{\"resetAt\":\"2026-01-01T05:00:00Z\"}}");
    require(onlyClaude && onlyClaude->claude && onlyClaude->claude->primary.usedPercent == 15.0 &&
        !onlyClaude->codex && !onlyClaude->antigravity, "partial bundle leaves other services unset");

    const auto flatFallback = parseQuotaBundle("{\"usedPercent\":55,\"models\":[{\"usedPercent\":12}]}");
    require(flatFallback && !flatFallback->claude && !flatFallback->codex && flatFallback->antigravity &&
        flatFallback->antigravity->primary.usedPercent == 55.0 && flatFallback->antigravity->models.size() == 1,
        "flat legacy quota.json falls back to antigravity only");

    const auto mixed = parseQuotaBundle("{\"claude\":{\"usedPercent\":10},\"usedPercent\":60}");
    require(mixed && mixed->claude && mixed->claude->primary.usedPercent == 10.0 && !mixed->codex &&
        mixed->antigravity && mixed->antigravity->primary.usedPercent == 60.0,
        "mixed keyed and flat quota.json");

    for (const char* json : {"", "{}", "[]", "{\"claude\":{}}", "{\"antigravity\":{\"models\":[{\"name\":\"x\"}]}}",
             "{\"claude\":[1,2]}", "{\"codex\":{\"usedPercent\":42"})
        require(!parseQuotaBundle(json), json);
}

void checkShown() {
    const Seconds now = newYear;
    const ScanStats read{2, false};
    const std::vector<Event> events{{now - hour, {900, 1000, 50000, 0}, 1}, {now - 2 * day, {4000, 6000, 0, 0}, 2}};

    // Nothing at all is not the same as nothing used.
    const auto empty = claudeShown({}, std::nullopt, {}, now);
    require(!empty.percent && pill(empty.percent).label == L"--%" && empty.panel.meters.size() == 2 && !empty.panel.meters[0].percent,
        "without a log the share is unknown");
    require(std::find(empty.panel.notes.begin(), empty.panel.notes.end(), std::wstring(noLogNote)) != empty.panel.notes.end() &&
        std::find(empty.panel.notes.begin(), empty.panel.notes.end(), std::wstring(privacyNote)) != empty.panel.notes.end(),
        "the panel says that there is no log, and what is read");
    const auto idle = claudeShown({}, std::nullopt, {}, now, read);
    require(idle.percent == 0.0 && idle.panel.meters[0].detail == L"この間の使用はありません" && !idle.panel.meters[1].percent,
        "a log without recent use is 0%");

    const auto pro = claudeShown(events, std::nullopt, {ClaudePlan::pro, 0, 0}, now, read);
    require(pro.percent == 1900.0 / 19000 * 100 && percentText(pro.percent) == L"10%" && !pro.panel.meters[1].percent, "the estimate of a plan");
    require(pro.panel.meters[0].detail == L"最も古い使用が外れるまで 4時間" && pro.panel.facts[0] == L"5 時間: 入力 900・出力 1K・キャッシュ 50K" &&
        pro.panel.facts[2] == L"プラン: Pro（非公式の目安 19K）" && pro.panel.notes.back() == unreadNote &&
        empty.panel.facts == std::vector<std::wstring>{L"プラン: Pro（非公式の目安 19K）"}, "what the panel says");
    const auto custom = claudeShown(events, std::nullopt, {ClaudePlan::custom, 3800, 23800}, now, read);
    require(custom.percent == 50.0 && custom.panel.meters[1].percent == 50.0 && custom.panel.facts[2] == L"プラン: カスタム（5 時間の上限 3.8K）",
        "limits of the user's own");
    require(!claudeShown(events, std::nullopt, {ClaudePlan::custom, 0, 0}, now, read).percent, "a custom plan without a limit");
    require(claudePlanLimit(ClaudePlan::max5x) == 88000 && claudePlanLimit(ClaudePlan::max20x) == 220000, "the other plans");

    // A quota file goes before the sums, and a window that has been reset since starts from nothing.
    Quota quota;
    quota.primary = {91.0, now + 2 * hour + 14 * minute};
    quota.secondary = {40.0, now - 1};
    const auto filed = claudeShown(events, quota, {}, now, read);
    require(filed.percent == 91.0 && pill(filed.percent).color == L"#E05A5A" && filed.panel.meters[0].detail == L"リセットまで 2時間14分" &&
        filed.panel.meters[1].percent == 0.0 && filed.panel.meters[1].detail == L"リセット済み", "a quota file for Claude");
    Quota counted;
    counted.usedTokens = 9500;
    const auto plain = claudeShown({}, counted, {ClaudePlan::pro, 0, 0}, now);
    require(plain.percent == 50.0 && plain.panel.meters[0].detail.empty(), "the tokens of a quota file against the plan");
    counted.limitTokens = 95000;
    require(claudeShown({}, counted, {}, now).percent == 10.0, "the tokens of a quota file against its own limit");

    RateLimits limits;
    limits.primary = {42.0, now + 90 * minute, 300.0};
    limits.secondary = {88.0, now - 5, 10080.0};
    limits.seen = now - 3 * minute;
    const auto codex = codexShown(events, limits, std::nullopt, {}, now, read);
    require(codex.percent == 42.0 && codex.panel.meters[0].title == L"5 時間の枠" && codex.panel.meters[0].detail == L"リセットまで 1時間30分" &&
        codex.panel.meters[1].title == L"7 日の枠" && codex.panel.meters[1].percent == 0.0, "the limits Codex records are shown");
    require(codex.panel.facts.back() == L"Codex が記録した値（3分前）", "how old the record is");
    const auto bare = codexShown(events, std::nullopt, std::nullopt, {}, now, read);
    require(!bare.percent && codexShown(events, std::nullopt, std::nullopt, {3800, 0}, now, read).percent == 50.0,
        "without recorded limits the tokens are held against the limit set");
    require(!codexShown({}, std::nullopt, std::nullopt, {3800, 0}, now).percent, "Codex without a log");
    require(codexShown({}, std::nullopt, quota, {}, now).percent == 91.0, "a quota file for Codex");

    const auto standby = antigravityShown(std::nullopt, std::nullopt, std::nullopt, {}, now);
    require(!standby.percent && standby.panel.meters.size() == 1 && standby.panel.meters[0].detail == L"quota.json がありません",
        "Antigravity waits for a quota file");
    for (const auto line : quotaGuide)
        require(std::find(standby.panel.notes.begin(), standby.panel.notes.end(), std::wstring(line)) != standby.panel.notes.end(),
            "the panel tells how to write the file");
    Quota models;
    models.models = {{L"A", {30.0, std::nullopt}}, {L"", {76.0, now + hour}}};
    models.sessions = 3;
    const auto byModel = antigravityShown(models, 10 * hour, Activity{2, 9, true}, {0, 5}, now);
    require(byModel.percent == 76.0 && byModel.panel.meters.size() == 3 && byModel.panel.meters[2].title == L"モデル 2" &&
        byModel.panel.meters[2].detail == L"リセットまで 1時間", "the fullest model stands on the top bar");
    require(byModel.panel.facts == std::vector<std::wstring>{L"セッション: 3", L"更新されたファイル: 5 時間 2 件・7 日 9 件以上"} &&
        byModel.panel.notes.front().find(L"10時間前の値") != std::wstring::npos, "sessions, activity and an old file");
    Quota tokens;
    tokens.usedTokens = 250;
    require(!antigravityShown(tokens, 0, std::nullopt, {}, now).percent &&
        antigravityShown(tokens, 0, std::nullopt, {1000, 5}, now).percent == 25.0, "tokens against the limit of the settings");

    // What the application is given stays within its limits: 128 units a text, 32 a title.
    for (const auto& shown : {empty, pro, filed, codex, standby, byModel}) {
        for (const auto& meter : shown.panel.meters) require(meter.title.size() <= 32 && meter.detail.size() <= 128, "a meter fits");
        for (const auto& fact : shown.panel.facts) require(!fact.empty() && fact.size() <= 128, "a fact fits");
        for (const auto& note : shown.panel.notes) require(!note.empty() && note.size() <= 128, "a note fits");
    }

    // Unified summary percent and overview line.
    AllShown none{empty, codexShown({}, std::nullopt, std::nullopt, {}, now), standby};
    require(!summaryPercent(none), "summaryPercent with no known values");
    AllShown singleZero;
    singleZero.claude.percent = 0.0;
    require(summaryPercent(singleZero) == 0.0, "summaryPercent preserves zero");
    AllShown mixedAll;
    mixedAll.claude.percent = 42.0;
    mixedAll.codex.percent = std::nan("");
    mixedAll.antigravity.percent = 76.0;
    require(summaryPercent(mixedAll) == 76.0, "summaryPercent returns max finite percent");
    require(overviewLine(empty) == noLogNote, "overviewLine shows noLogNote when no log exists");
    require(overviewLine(filed) == L"リセットまで 2時間14分・直近 7 日 0%", "overviewLine combines reset detail and secondary percent");
    require(overviewLine(standby) == L"quota.json がありません", "overviewLine shows missing quota.json for antigravity");
    Shown longDetail;
    longDetail.panel.meters.push_back({L"m", 10.0, std::wstring(200, L'あ')});
    require(overviewLine(longDetail).size() <= 128, "overviewLine fits in textUnits");
}

void write(const fs::path& file, std::string_view text, bool append = false) {
    std::ofstream out(file, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    require(out.good(), "a test file could not be written");
}

struct Scratch {
    fs::path folder;
    Scratch() {
        std::random_device random;
        folder = fs::current_path() / ("luardex-ai-usage-" + std::to_string(random()) + "-" + std::to_string(random()));
        fs::create_directories(folder);
    }
    ~Scratch() {
        std::error_code ignored;
        if (folder.filename().string().starts_with("luardex-ai-usage-")) fs::remove_all(folder, ignored);
    }
};

void checkFiles() {
    for (const char* name : {".credentials.json", "credentials.json", "auth.json", "AUTH.JSON", "oauth_creds.json", "token.json",
             "access_tokens.jsonl", "client_secret.json", "cookies.jsonl", "password.json", "api_key.json", "id.key", ".env", ".env.jsonl"})
        require(secretName(name) && !logName(name) && !quotaName(name), name);
    for (const char* name : {"session.jsonl", "ROLLOUT-2026.JSONL", "0b9f2c1e-agent.jsonl"}) require(logName(name) && !quotaName(name), name);
    for (const char* name : {"session.json", "history.jsonl.bak", "notes.txt", "jsonl", "quota.json"}) require(!logName(name), name);
    require(quotaName("quota.json") && quotaName("Usage.JSON") && !quotaName("quota.jsonl") && !quotaName("quota"), "the name of a quota file");

    const Scratch scratch;
    const std::atomic<bool> cancel{false};
    const Seconds now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const auto ago = [&](Seconds seconds) { return timeText(now - seconds); };
    const auto projects = scratch.folder / "home" / ".claude" / "projects";
    fs::create_directories(projects / "demo" / "session" / "subagents");
    const auto session = projects / "demo" / "session.jsonl";
    write(session, claudeLine(ago(60), "r1", "m1", 10, 20, 300) + "\n" + claudeLine(ago(50), "r1", "m1", 10, 25, 300) + "\r\n" +
        "{\"type\":\"user\",\"timestamp\":\"" + ago(40) + "\",\"message\":{\"content\":\"SYNTHETIC tokens\"}}\n" + "broken tokens {\n" +
        claudeLine(ago(8 * day), "r0", "m0", 1000, 1000) + "\n");
    write(projects / "demo" / "session" / "subagents" / "agent-1.jsonl", claudeLine(ago(6 * hour), "r2", "m2", 1, 2) + "\n");
    // None of these is a log, whatever stands in it.
    const std::string decoy = claudeLine(ago(30), "r9", "m9", 5000, 5000) + "\n";
    for (const char* name : {".credentials.json", "auth.jsonl", "session.json", "tokens.jsonl", "notes.txt"}) write(projects / "demo" / name, decoy);
    write(scratch.folder / "home" / ".claude" / ".credentials.json", decoy);

    Logs logs(Dialect::claude);
    auto found = logs.collect(projects, now, cancel);
    require(found.events.size() == 2 && !found.stats.partial && found.stats.files == 2 && logs.opened() == 2,
        "the logs of a folder: two files opened, and none of the others");
    require(sumWindow(found.events, now, fiveHours).tokens == Tokens{10, 25, 300, 0} &&
        sumWindow(found.events, now, sevenDays).tokens == Tokens{11, 27, 300, 0}, "the sums of what was found");
    // Nothing changed: nothing is opened again.
    found = logs.collect(projects, now, cancel);
    require(found.events.size() == 2 && logs.opened() == 2, "unchanged logs are not opened again");
    // A log that grew is read from where it ended, also where the last line was not yet whole.
    const std::string next = claudeLine(ago(5), "r3", "m3", 7, 8);
    write(session, next.substr(0, 40), true);
    found = logs.collect(projects, now, cancel);
    require(found.events.size() == 2 && logs.opened() == 3, "half a line is not counted");
    write(session, next.substr(40) + "\n", true);
    found = logs.collect(projects, now, cancel);
    require(found.events.size() == 3 && logs.opened() == 4 && sumWindow(found.events, now, fiveHours).tokens == Tokens{17, 33, 300, 0},
        "the rest of the line is read where the log grew");
    // A log written anew is read from its start.
    write(session, claudeLine(ago(3), "r4", "m4", 1, 1) + "\n");
    found = logs.collect(projects, now, cancel);
    require(found.events.size() == 2 && sumWindow(found.events, now, fiveHours).tokens == Tokens{1, 1, 0, 0}, "a log written anew");
    fs::remove(session);
    found = logs.collect(projects, now, cancel);
    require(found.events.size() == 1 && found.stats.files == 1, "a log that is gone is forgotten");
    require(logs.collect(scratch.folder / "nowhere", now, cancel).events.empty(), "a folder that is not there");

    // The limits of a pass.
    const auto many = scratch.folder / "many";
    fs::create_directories(many / "a" / "b" / "c");
    write(many / "long.jsonl", claudeLine(ago(9), "long", std::string(600, 'x'), 1, 1) + "\n" + claudeLine(ago(9), "short", "s", 2, 2) + "\n");
    write(many / "a" / "b" / "c" / "deep.jsonl", claudeLine(ago(9), "deep", "d", 4, 4) + "\n");
    ScanLimits tight;
    tight.line = 500;
    tight.depth = 2;
    Logs limited(Dialect::claude, tight);
    found = limited.collect(many, now, cancel);
    require(found.events.size() == 1 && found.events[0].tokens.input == 2, "a line that is too long and a folder that is too deep are passed over");
    ScanLimits one;
    one.files = 1;
    require(Logs(Dialect::claude, one).collect(many, now, cancel).stats.partial, "more logs than are kept");
    ScanLimits few;
    few.entries = 1;
    require(Logs(Dialect::claude, few).collect(many, now, cancel).stats.partial, "more entries than are looked at");
    ScanLimits small;
    small.bytes = 1;
    Logs slow(Dialect::claude, small);
    require(slow.collect(many, now, cancel).stats.partial, "more bytes than one pass reads");
    const std::atomic<bool> cancelled{true};
    require(Logs(Dialect::claude).collect(many, now, cancelled).events.empty(), "a cancelled pass reads nothing");

    // Codex: the newest limits of all the logs.
    const auto sessions = scratch.folder / "home" / ".codex" / "sessions" / "2026" / "01" / "01";
    fs::create_directories(sessions);
    const auto limitsLine = [&](Seconds seconds, int percent) {
        return "{\"timestamp\":\"" + ago(seconds) + "\",\"payload\":{\"info\":{\"last_token_usage\":{\"input_tokens\":100,\"output_tokens\":10}},"
            "\"rate_limits\":{\"primary\":{\"used_percent\":" + std::to_string(percent) + ",\"resets_in_seconds\":600}}}}\n";
    };
    write(sessions / "rollout-a.jsonl", limitsLine(500, 10) + limitsLine(100, 30));
    write(sessions / "rollout-b.jsonl", limitsLine(300, 20));
    write(scratch.folder / "home" / ".codex" / "auth.json", limitsLine(1, 99));
    Logs codex(Dialect::codex);
    found = codex.collect(scratch.folder / "home" / ".codex" / "sessions", now, cancel);
    require(found.events.size() == 3 && found.limits && found.limits->primary.usedPercent == 30.0 && found.limits->seen == now - 100 &&
        found.limits->primary.resetsAt == now + 500 && codex.opened() == 2, "the newest limits of the Codex logs");

    // A quota file: only an ordinary .json whose name tells of no credential, of a modest size, by its full path.
    const auto quota = scratch.folder / "quota.json";
    write(quota, "{\"usedPercent\": 42}");
    const auto loaded = loadQuota(quota);
    require(loaded && loaded->quota.primary.usedPercent == 42.0 && loaded->age >= 0 && loaded->age < hour, "a quota file is read");
    require(findQuota({}, scratch.folder)->quota.primary.usedPercent == 42.0 && !findQuota({}, {}) && !findQuota({}, scratch.folder / "many"),
        "quota.json in the folder of the plugin");
    for (const char* name : {"credentials.json", "auth.json", "quota.txt", "quota.jsonl"}) {
        write(scratch.folder / name, "{\"usedPercent\": 42}");
        require(!loadQuota(scratch.folder / name) && !findQuota(scratch.folder / name, scratch.folder), name);
    }
    require(!loadQuota("quota.json") && !loadQuota(scratch.folder) && !loadQuota(scratch.folder / "missing.json"), "not a file by its full path");
    write(scratch.folder / "large.json", "{\"usedPercent\": 42, \"pad\": \"" + std::string(quotaBytes, 'x') + "\"}");
    write(scratch.folder / "broken.json", "{\"usedPercent\": 42");
    require(!loadQuota(scratch.folder / "large.json") && !loadQuota(scratch.folder / "broken.json"), "too large, or not JSON");

    // Bundle quota file loading.
    const auto bundleFile = scratch.folder / "bundle.json";
    write(bundleFile, "{\"claude\":{\"usedPercent\":42},\"codex\":{\"usedPercent\":91}}");
    const auto loadedBundle = loadQuotaBundle(bundleFile);
    require(loadedBundle && loadedBundle->quotas.claude && loadedBundle->quotas.claude->primary.usedPercent == 42.0 &&
        loadedBundle->quotas.codex && loadedBundle->quotas.codex->primary.usedPercent == 91.0 &&
        !loadedBundle->quotas.antigravity && loadedBundle->age >= 0 && loadedBundle->age < hour, "a bundle quota file is read");
    const auto defaultBundle = findQuotaBundle({}, scratch.folder);
    require(defaultBundle && defaultBundle->quotas.antigravity &&
        defaultBundle->quotas.antigravity->primary.usedPercent == 42.0 && !findQuotaBundle({}, {}),
        "findQuotaBundle falls back to quota.json in dataFolder");
    require(!loadQuotaBundle(scratch.folder / "credentials.json") && !loadQuotaBundle(scratch.folder / "quota.txt") &&
        !loadQuotaBundle("bundle.json") && !loadQuotaBundle(scratch.folder / "large.json"),
        "bundle loader enforces the same file restrictions");

    // Activity: files are counted by when they were written, and none is opened.
    const auto activity = countActivity(scratch.folder / "home", cancel);
    require(activity.recent == activity.week && activity.week == 10 && !activity.partial, "files written lately are counted");
    require(countActivity(scratch.folder / "home", cancel, few).partial && countActivity(scratch.folder / "nowhere", cancel) == Activity{},
        "the count has a limit, and a missing folder counts nothing");
}
}

int main() {
    checkTime();
    checkWalk();
    checkClaude();
    checkCodex();
    checkWindows();
    checkWords();
    checkQuota();
    checkShown();
    checkFiles();
}
