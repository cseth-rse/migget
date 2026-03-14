/**
 * @file test_migget.cpp
 * @brief Comprehensive unit tests for migget.
 *
 * Build:
 *   g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
 *       -Iinclude tests/test_migget.cpp -o test_migget && ./test_migget
 */

#include <migget/migget.hpp>

#include <cassert>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <tuple>  // for std::ignore

// ──────────────────────────────────────────────────────────────────────────────
// Minimal test harness
// ──────────────────────────────────────────────────────────────────────────────

static int  g_tests_run    = 0;
static int  g_tests_passed = 0;
static int  g_tests_failed = 0;

/// Build a null-terminated argv array from a vector of strings.
/// SAFETY: strings outlive the argv array via the passed vector reference.
[[nodiscard]] static std::vector<char*>
make_argv(std::vector<std::string>& strings) noexcept {
    std::vector<char*> argv;
    argv.reserve(strings.size());
    for (auto& s : strings) { argv.push_back(s.data()); }
    return argv;
}

#define SECTION(name)  std::cout << "\n=== " name " ===\n"
#define CHECK(expr)                                               \
    do {                                                          \
        ++g_tests_run;                                            \
        if (expr) {                                               \
            ++g_tests_passed;                                     \
            std::cout << "  [PASS] " #expr "\n";                  \
        } else {                                                  \
            ++g_tests_failed;                                     \
            std::cout << "  [FAIL] " #expr                        \
                      << "  (" << __FILE__ << ':' << __LINE__ << ")\n"; \
        }                                                         \
    } while (false)

#define CHECK_THROWS(ExType, stmt)                                \
    do {                                                          \
        ++g_tests_run;                                            \
        bool caught_ = false;                                     \
        try { static_cast<void>(stmt); }                          \
        catch (const ExType&) { caught_ = true; }                \
        catch (...) {}                                            \
        if (caught_) {                                            \
            ++g_tests_passed;                                     \
            std::cout << "  [PASS] throws " #ExType ": " #stmt "\n"; \
        } else {                                                  \
            ++g_tests_failed;                                     \
            std::cout << "  [FAIL] expected throw " #ExType ": " #stmt \
                      << "  (" << __FILE__ << ':' << __LINE__ << ")\n"; \
        }                                                         \
    } while (false)

// ──────────────────────────────────────────────────────────────────────────────
// Tests
// ──────────────────────────────────────────────────────────────────────────────

static void test_basic_option() {
    SECTION("Basic option parsing");

    std::string file;
    std::vector<std::string> args_storage = {"prog", "--file", "hello.txt"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_option("--file", "-f").help("Input file").store_into(file);
    bool ok = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(ok);
    CHECK(file == "hello.txt");
}

static void test_short_option() {
    SECTION("Short option parsing");

    std::string file;
    std::vector<std::string> args_storage = {"prog", "-f", "data.csv"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_option("--file", "-f").store_into(file);
    bool ok = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(ok);
    CHECK(file == "data.csv");
}

static void test_equals_syntax() {
    SECTION("--option=value syntax");

    std::string output;
    std::vector<std::string> args_storage = {"prog", "--output=result.txt"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_option("--output", "-o").store_into(output);
    bool ok = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(ok);
    CHECK(output == "result.txt");
}

static void test_flag() {
    SECTION("Flag parsing");

    bool verbose = false;
    std::vector<std::string> args_storage = {"prog", "--verbose"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_flag("--verbose", "-v").store_into(verbose);
    std::ignore = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(verbose == true);
}

static void test_flag_absent() {
    SECTION("Flag absent stays false");

    bool verbose = false;
    std::vector<std::string> args_storage = {"prog"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_flag("--verbose", "-v").store_into(verbose);
    std::ignore = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(verbose == false);
}

static void test_int_conversion() {
    SECTION("Integer type conversion");

    int count = 0;
    std::vector<std::string> args_storage = {"prog", "--count", "42"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_option("--count", "-n").store_into(count);
    std::ignore = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(count == 42);
}

static void test_double_conversion() {
    SECTION("Double type conversion");

    double rate = 0.0;
    std::vector<std::string> args_storage = {"prog", "--rate", "3.14"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_option("--rate").store_into(rate);
    std::ignore = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(rate > 3.13 && rate < 3.15);
}

static void test_default_value() {
    SECTION("Default value applied when option absent");

    std::string mode;
    std::vector<std::string> args_storage = {"prog"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_option("--mode").default_value("fast").store_into(mode);
    std::ignore = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(mode == "fast");
}

static void test_required_option_missing() {
    SECTION("Required option missing throws");

    std::string file;
    std::vector<std::string> args_storage = {"prog"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_option("--file", "-f").required().store_into(file);

    CHECK_THROWS(migget::MissingRequiredOption,
                 p.parse(static_cast<int>(argv.size()), argv.data()));
}

static void test_unknown_option_throws() {
    SECTION("Unknown option throws");

    std::vector<std::string> args_storage = {"prog", "--bogus"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    CHECK_THROWS(migget::UnknownOption,
                 p.parse(static_cast<int>(argv.size()), argv.data()));
}

static void test_bad_int_conversion_throws() {
    SECTION("Bad integer conversion throws BadValueConversion");

    int count = 0;
    std::vector<std::string> args_storage = {"prog", "--count", "abc"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_option("--count").store_into(count);
    CHECK_THROWS(migget::BadValueConversion,
                 p.parse(static_cast<int>(argv.size()), argv.data()));
}

static void test_missing_option_value_throws() {
    SECTION("Missing option value throws MissingOptionValue");

    std::string file;
    std::vector<std::string> args_storage = {"prog", "--file"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_option("--file").store_into(file);
    CHECK_THROWS(migget::MissingOptionValue,
                 p.parse(static_cast<int>(argv.size()), argv.data()));
}

static void test_positional() {
    SECTION("Positional argument parsing");

    std::string src;
    std::vector<std::string> args_storage = {"prog", "input.txt"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_positional("source").store_into(src);
    std::ignore = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(src == "input.txt");
}

static void test_positional_required_missing() {
    SECTION("Required positional missing throws");

    std::string src;
    std::vector<std::string> args_storage = {"prog"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_positional("source").required().store_into(src);
    CHECK_THROWS(migget::MissingPositional,
                 p.parse(static_cast<int>(argv.size()), argv.data()));
}

static void test_variadic_positional() {
    SECTION("Variadic positional collects remaining args");

    std::vector<std::string> files;
    std::vector<std::string> args_storage = {"prog", "a.txt", "b.txt", "c.txt"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_positional("files").variadic_store_into(files);
    std::ignore = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(files.size() == 3U);
    CHECK(files[0] == "a.txt");
    CHECK(files[2] == "c.txt");
}

static void test_flag_cluster() {
    SECTION("Short flag clustering -xvf");

    bool x_flag = false, v_flag = false, f_flag = false;
    std::vector<std::string> args_storage = {"prog", "-xv"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_flag("--extract", "-x").store_into(x_flag);
    p.add_flag("--verbose", "-v").store_into(v_flag);
    p.add_flag("--force",   "-f").store_into(f_flag);
    std::ignore = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(x_flag == true);
    CHECK(v_flag == true);
    CHECK(f_flag == false);
}

static void test_end_of_options_marker() {
    SECTION("-- ends option parsing; rest treated as positionals");

    std::string src;
    std::vector<std::string> args_storage = {"prog", "--", "--not-an-option"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_positional("source").store_into(src);
    std::ignore = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(src == "--not-an-option");
}

static void test_help_returns_false() {
    SECTION("--help returns false (no throw)");

    std::vector<std::string> args_storage = {"prog", "--help"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog", "A test program.");
    std::streambuf* old = std::cout.rdbuf();
    std::ostringstream oss;
    std::cout.rdbuf(oss.rdbuf()); // redirect stdout
    const bool ok = p.parse(static_cast<int>(argv.size()), argv.data());
    std::cout.rdbuf(old);

    CHECK(ok == false);
    CHECK(!oss.str().empty());
}

static void test_is_set() {
    SECTION("is_set() reflects whether option appeared");

    bool verbose = false;
    std::vector<std::string> args_storage = {"prog", "--verbose"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_flag("--verbose", "-v").store_into(verbose);
    std::ignore = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(p.is_set("--verbose") == true);
    CHECK(p.is_set("-v")        == true);
}

static void test_multiple_options() {
    SECTION("Multiple named options in one parse call");

    std::string host;
    int         port   = 0;
    bool        tls    = false;
    std::string proto;

    std::vector<std::string> args_storage = {
        "prog", "--host", "example.com", "-p", "8443",
        "--tls", "--proto=https"
    };
    auto argv = make_argv(args_storage);

    migget::Parser p("prog", "Network tool.");
    p.add_option("--host", "-H").store_into(host);
    p.add_option("--port", "-p").store_into(port);
    p.add_flag("--tls",    "-t").store_into(tls);
    p.add_option("--proto").default_value("http").store_into(proto);
    std::ignore = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(host  == "example.com");
    CHECK(port  == 8443);
    CHECK(tls   == true);
    CHECK(proto == "https");
}

static void test_short_value_concatenated() {
    SECTION("Short option with value concatenated: -oFILE");

    std::string out;
    std::vector<std::string> args_storage = {"prog", "-oresult.bin"};
    auto argv = make_argv(args_storage);

    migget::Parser p("prog");
    p.add_option("--output", "-o").store_into(out);
    std::ignore = p.parse(static_cast<int>(argv.size()), argv.data());

    CHECK(out == "result.bin");
}

static void test_help_text_contains_names() {
    SECTION("Help text contains option names");

    migget::Parser p("mytool", "Does things.");
    std::string unused;
    bool        flag_unused = false;
    p.add_option("--input",   "-i").help("Input path").store_into(unused);
    p.add_flag  ("--dry-run", "-d").help("Dry run mode").store_into(flag_unused);

    const std::string ht = p.help_text();
    CHECK(ht.find("--input")   != std::string::npos);
    CHECK(ht.find("--dry-run") != std::string::npos);
    CHECK(ht.find("mytool")    != std::string::npos);
    CHECK(ht.find("--help")    != std::string::npos);
}

static void test_duplicate_registration_throws() {
    SECTION("Duplicate option name throws std::invalid_argument");

    migget::Parser p("prog");
    std::string a, b;
    p.add_option("--file", "-f").store_into(a);
    CHECK_THROWS(std::invalid_argument,
                 p.add_option("--file").store_into(b));
}

// ──────────────────────────────────────────────────────────────────────────────
// main
// ──────────────────────────────────────────────────────────────────────────────

int main() {
    std::cout << "migget test suite\n";
    std::cout << std::string(60, '-') << '\n';

    test_basic_option();
    test_short_option();
    test_equals_syntax();
    test_flag();
    test_flag_absent();
    test_int_conversion();
    test_double_conversion();
    test_default_value();
    test_required_option_missing();
    test_unknown_option_throws();
    test_bad_int_conversion_throws();
    test_missing_option_value_throws();
    test_positional();
    test_positional_required_missing();
    test_variadic_positional();
    test_flag_cluster();
    test_end_of_options_marker();
    test_help_returns_false();
    test_is_set();
    test_multiple_options();
    test_short_value_concatenated();
    test_help_text_contains_names();
    test_duplicate_registration_throws();

    std::cout << '\n' << std::string(60, '-') << '\n';
    std::cout << "Results: " << g_tests_passed << '/' << g_tests_run
              << " passed";
    if (g_tests_failed > 0) {
        std::cout << "  (" << g_tests_failed << " FAILED)";
    }
    std::cout << '\n';

    return g_tests_failed > 0 ? 1 : 0;
}
