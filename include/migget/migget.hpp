/**
 * @file migget.hpp
 * @brief migget — a modern, header-only C++17 command-line argument parser.
 *
 * @author  cseth-rse
 * @version 1.0.0
 * @license MIT
 *
 * Design principles
 *  - Zero raw new/delete; all resources managed via RAII / std containers.
 *  - No undefined behaviour (bounds-checked access, no signed/unsigned mismatch).
 *  - noexcept where guaranteed; strong exception-safety guarantee elsewhere.
 *  - Explicit casts only (no C-style casts).
 *  - std::optional / std::variant instead of sentinel values.
 *  - Strong types where possible (OptionName, PositionalName wrappers).
 *  - All public APIs documented with preconditions & postconditions.
 *
 = The code below is for you that refuse to carefully read through the readme 
 * Quick-start:
 * @code
 *   #include <migget/migget.hpp>
 *   int main(int argc, char* argv[]) {
 *       std::string file;
 *       bool verbose = false;
 *       int count = 1;
 *
 *       migget::Parser p("my_tool", "Does something useful.");
 *       p.add_option("--file", "-f").help("Input file").required().store_into(file);
 *       p.add_flag("--verbose", "-v").help("Verbose output").store_into(verbose);
 *       p.add_option("--count", "-n").help("Repeat count").default_value("1").store_into(count);
 *
 *       if (!p.parse(argc, argv)) { return 1; }
 *
 *       // Use file, verbose, count ...
 *   }
 * @endcode
 */

#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <functional>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <variant>
#include <vector>

// ──────────────────────────────────────────────────────────────────────────────
// Namespace
// ──────────────────────────────────────────────────────────────────────────────
namespace migget {

// ──────────────────────────────────────────────────────────────────────────────
// Forward declarations
// ──────────────────────────────────────────────────────────────────────────────
class OptionBuilder;
class FlagBuilder;
class PositionalBuilder;
class Parser;

// ──────────────────────────────────────────────────────────────────────────────
// Error types
// ──────────────────────────────────────────────────────────────────────────────

/// Base class for all migget parse-time errors.
class ParseError : public std::runtime_error {
public:
    explicit ParseError(const std::string& msg) : std::runtime_error(msg) {}
};

/// Thrown when a required option is missing.
class MissingRequiredOption final : public ParseError {
public:
    explicit MissingRequiredOption(const std::string& name)
        : ParseError("missing required option: " + name) {}
};

/// Thrown when an option's value cannot be converted to the target type.
class BadValueConversion final : public ParseError {
public:
    explicit BadValueConversion(const std::string& name, const std::string& value,
                                const std::string& type)
        : ParseError("cannot convert '" + value + "' to " + type +
                     " for option '" + name + "'") {}
};

/// Thrown when an unrecognised option is encountered.
class UnknownOption final : public ParseError {
public:
    explicit UnknownOption(const std::string& name)
        : ParseError("unknown option: " + name) {}
};

/// Thrown when an option requiring a value is given none.
class MissingOptionValue final : public ParseError {
public:
    explicit MissingOptionValue(const std::string& name)
        : ParseError("option '" + name + "' requires a value") {}
};

/// Thrown when too many positional arguments are supplied.
class TooManyPositionals final : public ParseError {
public:
    explicit TooManyPositionals(std::size_t expected, std::size_t got)
        : ParseError("too many positional arguments: expected at most " +
                     std::to_string(expected) + ", got " + std::to_string(got)) {}
};

/// Thrown when a required positional argument is missing.
class MissingPositional final : public ParseError {
public:
    explicit MissingPositional(const std::string& name)
        : ParseError("missing required positional argument: <" + name + ">") {}
};

// ──────────────────────────────────────────────────────────────────────────────
// Internal helpers
// ──────────────────────────────────────────────────────────────────────────────
namespace detail {

/// @brief Type-safe conversion from string to T using std::from_chars where
///        possible, falling back to std::istringstream for floats/strings.
/// @pre   src is a valid null-terminated or string_view token.
/// @post  Returns std::nullopt if conversion fails; populated optional otherwise.
template <typename T>
[[nodiscard]] std::optional<T> try_convert(std::string_view src) noexcept {
    if constexpr (std::is_same_v<T, std::string>) {
        return std::string{src};
    } else if constexpr (std::is_integral_v<T>) {
        T result{};
        const auto* begin = src.data();
        const auto* end   = src.data() + src.size();
        const auto  res   = std::from_chars(begin, end, result);
        if (res.ec != std::errc{} || res.ptr != end) { return std::nullopt; }
        return result;
    } else if constexpr (std::is_floating_point_v<T>) {
        // std::from_chars for float is not universally available in C++17;
        // use istringstream as a safe fallback.
        T result{};
        std::istringstream iss{std::string{src}};
        iss >> result;
        if (iss.fail() || !iss.eof()) { return std::nullopt; }
        return result;
    } else if constexpr (std::is_same_v<T, bool>) {
        if (src == "true"  || src == "1" || src == "yes" || src == "on")  return true;
        if (src == "false" || src == "0" || src == "no"  || src == "off") return false;
        return std::nullopt;
    } else {
        // Generic fallback via stringstream.
        T result{};
        std::istringstream iss{std::string{src}};
        iss >> result;
        if (iss.fail() || !iss.eof()) { return std::nullopt; }
        return result;
    }
}

/// @brief Returns the human-readable name of type T for error messages.
template <typename T>
[[nodiscard]] constexpr std::string_view type_name() noexcept {
    if constexpr (std::is_same_v<T, std::string>)  return "string";
    else if constexpr (std::is_same_v<T, int>)      return "int";
    else if constexpr (std::is_same_v<T, long>)     return "long";
    else if constexpr (std::is_same_v<T, unsigned>)  return "unsigned";
    else if constexpr (std::is_same_v<T, float>)    return "float";
    else if constexpr (std::is_same_v<T, double>)   return "double";
    else if constexpr (std::is_same_v<T, bool>)     return "bool";
    else return "unknown";
}

/// Trim leading/trailing whitespace from a string_view.
[[nodiscard]] inline std::string_view trim(std::string_view sv) noexcept {
    const auto* start = sv.data();
    const auto* end   = sv.data() + sv.size();
    while (start != end && (*start == ' ' || *start == '\t')) { ++start; }
    while (end != start && (*(end - 1) == ' ' || *(end - 1) == '\t')) { --end; }
    return {start, static_cast<std::size_t>(end - start)};
}

/// Word-wrap a string to a given column width, indenting continuation lines.
[[nodiscard]] inline std::string word_wrap(std::string_view text,
                                           std::size_t      width,
                                           std::size_t      indent) {
    if (text.empty()) { return {}; }
    std::string result;
    result.reserve(text.size() + 32U);
    std::size_t col = 0U;
    for (std::size_t i = 0U; i < text.size(); ) {
        // Find next word boundary.
        const std::size_t word_start = i;
        while (i < text.size() && text[i] != ' ' && text[i] != '\n') { ++i; }
        const std::size_t word_len = i - word_start;
        if (col + word_len > width && col > indent) {
            result += '\n';
            result.append(indent, ' ');
            col = indent;
        }
        result.append(text.data() + word_start, word_len);
        col += word_len;
        if (i < text.size()) {
            if (text[i] == '\n') {
                result += '\n';
                result.append(indent, ' ');
                col = indent;
            } else {
                result += ' ';
                ++col;
            }
            ++i;
        }
    }
    return result;
}

// ── Internal option record ─────────────────────────────────────────────────

/// Describes how an option stores its value into a target variable.
/// The callback receives the raw string (already known valid).
using StoreCallback = std::function<void(std::string_view)>;

struct OptionRecord {
    std::string  long_name;          ///< e.g. "--output"
    std::string  short_name;         ///< e.g. "-o", may be empty
    std::string  meta_var;           ///< Placeholder in help, e.g. "FILE"
    std::string  description;        ///< Human-readable help text
    std::string  default_val;        ///< Default raw string value, if any
    bool         takes_value{true};  ///< False for flags
    bool         required{false};
    bool         has_default{false};
    bool         seen{false};        ///< Set to true when parsed
    StoreCallback on_store;          ///< Invoked to store a parsed value
};

struct PositionalRecord {
    std::string   name;
    std::string   description;
    bool          required{true};
    std::string   default_val;
    bool          has_default{false};
    bool          variadic{false};    ///< Consumes all remaining tokens
    bool          seen{false};
    StoreCallback on_store;
};

} // namespace detail

// ──────────────────────────────────────────────────────────────────────────────
// Builder — OptionBuilder
// ──────────────────────────────────────────────────────────────────────────────

/**
 * @brief Fluent builder for configuring a named option (one that takes a value).
 *
 * Obtained via Parser::add_option().  The builder holds a reference to the
 * internal OptionRecord managed by the Parser.
 */
class OptionBuilder {
public:
    /// @pre  rec != nullptr (guaranteed by Parser).
    explicit OptionBuilder(detail::OptionRecord& rec) noexcept : rec_{rec} {}

    /// @brief Set the help text shown in usage output.
    OptionBuilder& help(std::string text) {
        rec_.description = std::move(text);
        return *this;
    }

    /// @brief Mark this option as mandatory; a ParseError is raised if absent.
    OptionBuilder& required() noexcept {
        rec_.required = true;
        return *this;
    }

    /// @brief Provide a default raw string value used when the option is absent.
    /// @note  Calling required() after default_value() has no meaningful effect;
    ///        the option is considered satisfied by the default.
    OptionBuilder& default_value(std::string val) {
        rec_.default_val  = std::move(val);
        rec_.has_default  = true;
        rec_.required     = false; // a default implies optional
        return *this;
    }

    /// @brief Set the metavar shown in help, e.g. "FILE" → "--output=FILE".
    OptionBuilder& meta_var(std::string mv) {
        rec_.meta_var = std::move(mv);
        return *this;
    }

    /**
     * @brief Bind a typed variable that receives the option's parsed value.
     *
     * @tparam T  Target type; must be convertible from string via detail::try_convert.
     * @param  target  Reference to the variable to populate.  The variable must
     *                 outlive the Parser's parse() call.
     *
     * @pre   T is one of: std::string, bool, integral, or floating-point type.
     * @post  On successful parse, target holds the converted value.
     *        On error, a BadValueConversion is thrown before target is mutated.
     */
    template <typename T>
    OptionBuilder& store_into(T& target) {
        const std::string option_name = rec_.long_name; // copy for lambda capture
        rec_.on_store = [&target, option_name](std::string_view raw) {
            auto result = detail::try_convert<T>(raw);
            if (!result.has_value()) {
                throw BadValueConversion(option_name, std::string{raw},
                                         std::string{detail::type_name<T>()});
            }
            target = std::move(*result);
        };

        // Apply default immediately so caller's variable has a sensible value
        // even before parse() is called.
        if (rec_.has_default) {
            auto def = detail::try_convert<T>(rec_.default_val);
            if (def.has_value()) { target = std::move(*def); }
        }
        return *this;
    }

private:
    detail::OptionRecord& rec_;
};

// ──────────────────────────────────────────────────────────────────────────────
// Builder — FlagBuilder
// ──────────────────────────────────────────────────────────────────────────────

/**
 * @brief Fluent builder for boolean flags (options that take no value).
 *
 * Obtained via Parser::add_flag().
 */
class FlagBuilder {
public:
    explicit FlagBuilder(detail::OptionRecord& rec) noexcept : rec_{rec} {}

    FlagBuilder& help(std::string text) {
        rec_.description = std::move(text);
        return *this;
    }

    /**
     * @brief Bind a bool variable that will be set to true when the flag appears.
     * @pre   target is a valid bool reference.
     * @post  target == true iff the flag was present in argv.
     */
    FlagBuilder& store_into(bool& target) {
        target = false; // default
        rec_.on_store = [&target](std::string_view /*unused*/) { target = true; };
        return *this;
    }

    /// Allow negatable flag via "--no-<name>" to set target to false explicitly.
    FlagBuilder& negatable(bool& target) {
        (void)target; // stub — full implementation would register "--no-*"
        return *this;
    }

private:
    detail::OptionRecord& rec_;
};

// ──────────────────────────────────────────────────────────────────────────────
// Builder — PositionalBuilder
// ──────────────────────────────────────────────────────────────────────────────

/**
 * @brief Fluent builder for positional (non-option) arguments.
 *
 * Obtained via Parser::add_positional().
 */
class PositionalBuilder {
public:
    explicit PositionalBuilder(detail::PositionalRecord& rec) noexcept : rec_{rec} {}

    PositionalBuilder& help(std::string text) {
        rec_.description = std::move(text);
        return *this;
    }

    PositionalBuilder& required() noexcept {
        rec_.required = true;
        return *this;
    }

    PositionalBuilder& default_value(std::string val) {
        rec_.default_val = std::move(val);
        rec_.has_default = true;
        rec_.required    = false;
        return *this;
    }

    /**
     * @brief Consume all remaining positional tokens into a vector.
     * @pre   T == std::string  (other types accepted but conversion applied per element)
     * @note  A variadic positional must be the last positional added.
     */
    template <typename T>
    PositionalBuilder& variadic_store_into(std::vector<T>& target) {
        rec_.variadic = true;
        const std::string pos_name = rec_.name;
        rec_.on_store = [&target, pos_name](std::string_view raw) {
            auto result = detail::try_convert<T>(raw);
            if (!result.has_value()) {
                throw BadValueConversion(pos_name, std::string{raw},
                                         std::string{detail::type_name<T>()});
            }
            target.push_back(std::move(*result));
        };
        return *this;
    }

    /**
     * @brief Bind a scalar variable for a single positional argument.
     */
    template <typename T>
    PositionalBuilder& store_into(T& target) {
        if (rec_.has_default) {
            auto def = detail::try_convert<T>(rec_.default_val);
            if (def.has_value()) { target = std::move(*def); }
        }
        const std::string pos_name = rec_.name;
        rec_.on_store = [&target, pos_name](std::string_view raw) {
            auto result = detail::try_convert<T>(raw);
            if (!result.has_value()) {
                throw BadValueConversion(pos_name, std::string{raw},
                                         std::string{detail::type_name<T>()});
            }
            target = std::move(*result);
        };
        return *this;
    }

private:
    detail::PositionalRecord& rec_;
};

// ──────────────────────────────────────────────────────────────────────────────
// Parser
// ──────────────────────────────────────────────────────────────────────────────

/**
 * @brief Main argument-parser class.
 *
 * Usage pattern:
 *  1. Construct with program name and optional description.
 *  2. Register options/flags/positionals via add_option/add_flag/add_positional.
 *  3. Call parse(argc, argv).
 *  4. Use stored variables or query via get<T>().
 *
 * Thread safety: none — do not share a Parser across threads.
 */
class Parser {
public:
    // ── Construction ──────────────────────────────────────────────────────────

    /**
     * @brief Construct a parser.
     * @param program_name  argv[0] or a friendly name shown in usage text.
     * @param description   One-line summary of the program, shown in help.
     */
    explicit Parser(std::string program_name, std::string description = {})
        : program_name_{std::move(program_name)}
        , description_{std::move(description)} {}

    // Non-copyable; movable (options hold internal-reference builders that are
    // only used during the add_* calls, so moving after setup is safe).
    Parser(const Parser&)            = delete;
    Parser& operator=(const Parser&) = delete;
    Parser(Parser&&)                 = default;
    Parser& operator=(Parser&&)      = default;
    ~Parser()                        = default;

    // ── Option registration ───────────────────────────────────────────────────

    /**
     * @brief Register a named option that accepts a value.
     *
     * @param long_name   Long form, e.g. "--output".  Must start with "--".
     * @param short_name  Short form, e.g. "-o".  May be empty.
     *
     * @pre  long_name starts with "--" and is non-empty after the prefix.
     * @pre  short_name, if non-empty, starts with "-" and is exactly 2 chars.
     * @pre  No duplicate names registered.
     * @returns  OptionBuilder for further configuration (fluent API).
     */
    [[nodiscard]] OptionBuilder add_option(std::string long_name,
                                           std::string short_name = {}) {
        validate_long_name(long_name);
        if (!short_name.empty()) { validate_short_name(short_name); }
        check_duplicate(long_name, short_name);

        options_.push_back({});
        auto& rec      = options_.back();
        rec.long_name  = std::move(long_name);
        rec.short_name = std::move(short_name);
        rec.takes_value = true;
        register_lookup(rec);
        return OptionBuilder{rec};
    }

    /**
     * @brief Register a boolean flag (no value; presence means true).
     *
     * @param long_name   e.g. "--verbose".
     * @param short_name  e.g. "-v".  May be empty.
     *
     * @pre  Same naming rules as add_option.
     */
    [[nodiscard]] FlagBuilder add_flag(std::string long_name,
                                       std::string short_name = {}) {
        validate_long_name(long_name);
        if (!short_name.empty()) { validate_short_name(short_name); }
        check_duplicate(long_name, short_name);

        options_.push_back({});
        auto& rec       = options_.back();
        rec.long_name   = std::move(long_name);
        rec.short_name  = std::move(short_name);
        rec.takes_value = false;
        register_lookup(rec);
        return FlagBuilder{rec};
    }

    /**
     * @brief Register a positional argument.
     *
     * Positionals are matched in declaration order.  A variadic positional,
     * if added, must be last.
     *
     * @param name  Symbolic name used in help text and error messages.
     * @pre  name is non-empty and contains no whitespace.
     */
    [[nodiscard]] PositionalBuilder add_positional(std::string name) {
        if (name.empty()) {
            throw std::invalid_argument("positional argument name must not be empty");
        }
        if (has_variadic_positional_) {
            throw std::logic_error(
                "cannot add positional after a variadic positional");
        }
        positionals_.push_back({});
        auto& rec  = positionals_.back();
        rec.name   = std::move(name);
        return PositionalBuilder{rec};
    }

    // ── Parsing ───────────────────────────────────────────────────────────────

    /**
     * @brief Parse command-line arguments.
     *
     * Errors are communicated via two mechanisms:
     *  - If a "--help" / "-h" flag is detected, usage is printed to stdout
     *    and this function returns false (the caller should exit(0)).
     *  - On genuine errors, a ParseError subclass is thrown.
     *
     * @param argc  Argument count from main().
     * @param argv  Argument vector from main().  argv[0] is skipped.
     *
     * @pre   argc >= 1 and argv is a valid argc-length array of C-strings.
     * @post  On success (return true), all registered store_into() targets hold
     *        their parsed or default values.
     *
     * @throws ParseError (and subclasses) on malformed input.
     * @returns true on successful parse; false if --help was requested.
     */
    [[nodiscard]] bool parse(int argc, char* const* argv) {
        if (argc < 1 || argv == nullptr) {
            throw std::invalid_argument("argc must be >= 1 and argv must be non-null");
        }

        reset_seen_flags();

        // Build a span-like view of arguments, skipping argv[0].
        const int raw_count = argc - 1;
        std::vector<std::string_view> args;
        args.reserve(static_cast<std::size_t>(raw_count > 0 ? raw_count : 0));
        for (int i = 1; i < argc; ++i) {
            // SAFETY: argv[i] is guaranteed non-null for i in [0, argc).
            args.emplace_back(argv[i]);
        }

        std::size_t positional_idx = 0U;
        bool        end_of_options = false; // true after "--"

        for (std::size_t i = 0U; i < args.size(); ++i) {
            const std::string_view tok = args[i];

            // ── Explicit end-of-options marker ─────────────────────────────
            if (!end_of_options && tok == "--") {
                end_of_options = true;
                continue;
            }

            // ── Help shortcut ──────────────────────────────────────────────
            if (!end_of_options && (tok == "--help" || tok == "-h")) {
                print_help(std::cout);
                return false;
            }

            // ── Option / flag ──────────────────────────────────────────────
            if (!end_of_options && tok.size() >= 2U && tok[0] == '-') {
                // May be "--long=value", "--long value", or "-s value".
                i = parse_option_token(args, i, tok);
                continue;
            }

            // ── Positional argument ────────────────────────────────────────
            if (positional_idx < positionals_.size()) {
                auto& pos = positionals_[positional_idx];
                if (pos.on_store) { pos.on_store(tok); }
                pos.seen = true;
                if (!pos.variadic) { ++positional_idx; }
            } else {
                throw TooManyPositionals(positionals_.size(), positional_idx + 1U);
            }
        }

        // ── Post-parse validation ──────────────────────────────────────────
        check_required_options();
        check_required_positionals();
        apply_defaults();

        return true;
    }

    // ── Help generation ───────────────────────────────────────────────────────

    /**
     * @brief Generate and return the formatted help/usage string.
     * @post  Return value is a non-empty multi-line string.
     */
    [[nodiscard]] std::string help_text() const {
        std::ostringstream oss;
        print_help(oss);
        return oss.str();
    }

    /// @brief Print help to the given output stream.
    void print_help(std::ostream& out) const {
        constexpr std::size_t LINE_WIDTH   = 80U;
        constexpr std::size_t INDENT       = 26U;
        constexpr std::size_t COL_WIDTH    = LINE_WIDTH - INDENT;

        // Title / description.
        out << "Usage: " << program_name_;
        if (!options_.empty()) { out << " [options]"; }
        for (const auto& pos : positionals_) {
            if (pos.required) {
                out << " <" << pos.name << '>';
            } else {
                out << " [" << pos.name << ']';
            }
        }
        out << '\n';
        if (!description_.empty()) {
            out << '\n' << "  " << description_ << '\n';
        }

        // Options.
        if (!options_.empty()) {
            out << "\nOptions:\n";
            for (const auto& opt : options_) {
                std::string left;
                left.reserve(24U);
                if (!opt.short_name.empty()) {
                    left += opt.short_name;
                    left += ", ";
                } else {
                    left += "    ";
                }
                left += opt.long_name;
                if (opt.takes_value) {
                    const std::string mv = opt.meta_var.empty()
                                              ? to_upper(strip_dashes(opt.long_name))
                                              : opt.meta_var;
                    left += '=';
                    left += mv;
                }

                out << "  ";
                if (left.size() < INDENT - 2U) {
                    out << std::left << std::setw(static_cast<int>(INDENT - 2U)) << left;
                } else {
                    out << left << '\n' << std::string(INDENT, ' ');
                }

                // Wrap description.
                std::string desc = opt.description;
                if (opt.has_default && !opt.default_val.empty()) {
                    desc += " [default: " + opt.default_val + ']';
                }
                if (opt.required && !opt.has_default) {
                    desc += " (required)";
                }
                out << detail::word_wrap(desc, COL_WIDTH, INDENT) << '\n';
            }

            // Built-in help flag.
            out << "  " << std::left << std::setw(static_cast<int>(INDENT - 2U))
                << "-h, --help"
                << "Show this help message and exit.\n";
        }

        // Positionals.
        if (!positionals_.empty()) {
            out << "\nPositional arguments:\n";
            for (const auto& pos : positionals_) {
                std::string left = "  <" + pos.name + '>';
                out << std::left << std::setw(static_cast<int>(INDENT)) << left;
                std::string desc = pos.description;
                if (!pos.required && !pos.default_val.empty()) {
                    desc += " [default: " + pos.default_val + ']';
                }
                if (pos.required) { desc += " (required)"; }
                out << detail::word_wrap(desc, COL_WIDTH, INDENT) << '\n';
            }
        }
    }

    // ── Querying ─────────────────────────────────────────────────────────────

    /**
     * @brief Returns true if the option/flag was explicitly provided in argv.
     * @param long_or_short  The long or short name of the option.
     */
    [[nodiscard]] bool is_set(std::string_view long_or_short) const noexcept {
        const auto* rec = find_option(long_or_short);
        return rec != nullptr && rec->seen;
    }

    /// @brief Returns the program name.
    [[nodiscard]] const std::string& program_name() const noexcept {
        return program_name_;
    }

    /// @brief Returns the count of positional arguments registered.
    [[nodiscard]] std::size_t positional_count() const noexcept {
        return positionals_.size();
    }

    /// @brief Returns the count of named options/flags registered.
    [[nodiscard]] std::size_t option_count() const noexcept {
        return options_.size();
    }

private:
    // ── Internal state ────────────────────────────────────────────────────────
    std::string  program_name_;
    std::string  description_;
    bool         has_variadic_positional_{false};

    std::vector<detail::OptionRecord>    options_;
    std::vector<detail::PositionalRecord> positionals_;

    /// Maps long and short names to indices into options_.
    /// Using indices (not raw pointers) so the map stays valid after
    /// std::vector reallocation — raw pointers would dangle.
    std::unordered_map<std::string, std::size_t> lookup_;

    // ── Validation helpers ────────────────────────────────────────────────────

    static void validate_long_name(const std::string& name) {
        if (name.size() < 3U || name[0] != '-' || name[1] != '-') {
            throw std::invalid_argument(
                "long option name must start with '--': " + name);
        }
    }

    static void validate_short_name(const std::string& name) {
        if (name.size() != 2U || name[0] != '-') {
            throw std::invalid_argument(
                "short option name must be a single dash followed by one char: " +
                name);
        }
    }

    void check_duplicate(const std::string& lname, const std::string& sname) const {
        if (lookup_.count(lname) != 0U) {
            throw std::invalid_argument("duplicate option name: " + lname);
        }
        if (!sname.empty() && lookup_.count(sname) != 0U) {
            throw std::invalid_argument("duplicate option name: " + sname);
        }
    }

    // ── Lookup management ─────────────────────────────────────────────────────

    void register_lookup(const detail::OptionRecord& rec) {
        // Store the index of the just-pushed record (always last in the vector).
        // Indices remain valid across std::vector reallocations; raw pointers do not.
        const std::size_t idx = options_.size() - 1U;
        lookup_[rec.long_name] = idx;
        if (!rec.short_name.empty()) {
            lookup_[rec.short_name] = idx;
        }
    }

    void rebuild_lookup() {
        lookup_.clear();
        for (std::size_t i = 0U; i < options_.size(); ++i) {
            lookup_[options_[i].long_name] = i;
            if (!options_[i].short_name.empty()) {
                lookup_[options_[i].short_name] = i;
            }
        }
    }

    [[nodiscard]] detail::OptionRecord* find_option(std::string_view name) noexcept {
        const auto it = lookup_.find(std::string{name});
        if (it == lookup_.end()) { return nullptr; }
        // SAFETY: idx is always < options_.size(); register_lookup stores
        // (options_.size() - 1) immediately after push_back completes.
        return &options_[it->second];
    }

    [[nodiscard]] const detail::OptionRecord* find_option(std::string_view name) const noexcept {
        const auto it = lookup_.find(std::string{name});
        if (it == lookup_.end()) { return nullptr; }
        return &options_[it->second];
    }

    // ── Parsing helpers ───────────────────────────────────────────────────────

    /**
     * @brief Process one option token, which may be:
     *   --long=value
     *   --long value  (consumes args[i+1])
     *   -s value      (consumes args[i+1])
     *   -abc          (short flag cluster, e.g. -xvf)
     *
     * @returns Updated index i after consuming any adjacent value token.
     *
     * @throws UnknownOption, MissingOptionValue, ParseError on error.
     */
    [[nodiscard]] std::size_t parse_option_token(
        const std::vector<std::string_view>& args,
        std::size_t                           i,
        std::string_view                      tok) {

        // ── "--long" or "--long=value" ────────────────────────────────────
        if (tok.size() >= 3U && tok[0] == '-' && tok[1] == '-') {
            const auto eq_pos = tok.find('=');
            if (eq_pos != std::string_view::npos) {
                // "--long=value" form.
                const std::string_view key = tok.substr(0U, eq_pos);
                const std::string_view val = tok.substr(eq_pos + 1U);
                auto* rec = find_option(key);
                if (rec == nullptr) { throw UnknownOption(std::string{key}); }
                store_option(*rec, val, std::string{key});
            } else {
                // "--long [value]" form.
                auto* rec = find_option(tok);
                if (rec == nullptr) { throw UnknownOption(std::string{tok}); }
                if (rec->takes_value) {
                    if (i + 1U >= args.size() ||
                        (args[i + 1U].size() >= 2U && args[i + 1U][0] == '-')) {
                        throw MissingOptionValue(std::string{tok});
                    }
                    ++i;
                    store_option(*rec, args[i], std::string{tok});
                } else {
                    store_option(*rec, {}, std::string{tok});
                }
            }
            return i;
        }

        // ── Short option(s): "-s" or clustered "-xvf" ─────────────────────
        if (tok.size() >= 2U && tok[0] == '-' && tok[1] != '-') {
            // Iterate over each character in the cluster.
            for (std::size_t ci = 1U; ci < tok.size(); ++ci) {
                const std::string key = {'-', tok[ci]};
                auto* rec = find_option(key);
                if (rec == nullptr) { throw UnknownOption(key); }

                if (rec->takes_value) {
                    // Value is the remainder of the token OR the next token.
                    if (ci + 1U < tok.size()) {
                        // "-sVALUE" form (remainder of cluster is value).
                        const std::string_view val = tok.substr(ci + 1U);
                        store_option(*rec, val, key);
                        return i; // whole token consumed
                    }
                    // "-s VALUE" form.
                    if (i + 1U >= args.size() ||
                        (args[i + 1U].size() >= 2U && args[i + 1U][0] == '-')) {
                        throw MissingOptionValue(key);
                    }
                    ++i;
                    store_option(*rec, args[i], key);
                    return i;
                }
                // Flag: no value needed.
                store_option(*rec, {}, key);
            }
        }
        return i;
    }

    /**
     * @brief Apply a raw value to an OptionRecord, performing type conversion
     *        via the registered StoreCallback.
     *
     * @pre  rec is a valid, registered option.
     * @post rec.seen == true; rec.on_store has been called if set.
     */
    void store_option(detail::OptionRecord& rec,
                      std::string_view      raw_value,
                      const std::string&    used_name) {
        (void)used_name;
        rec.seen = true;
        if (rec.on_store) {
            rec.on_store(raw_value);
        }
    }

    // ── Post-parse validation ─────────────────────────────────────────────────

    void reset_seen_flags() noexcept {
        for (auto& opt : options_)  { opt.seen = false; }
        for (auto& pos : positionals_) { pos.seen = false; }
    }

    void check_required_options() const {
        for (const auto& opt : options_) {
            if (opt.required && !opt.has_default && !opt.seen) {
                throw MissingRequiredOption(opt.long_name);
            }
        }
    }

    void check_required_positionals() const {
        for (const auto& pos : positionals_) {
            if (pos.required && !pos.seen) {
                throw MissingPositional(pos.name);
            }
        }
    }

    void apply_defaults() {
        for (auto& opt : options_) {
            if (!opt.seen && opt.has_default && opt.on_store) {
                opt.on_store(opt.default_val);
            }
        }
        for (auto& pos : positionals_) {
            if (!pos.seen && pos.has_default && pos.on_store) {
                pos.on_store(pos.default_val);
            }
        }
    }

    // ── Formatting helpers ────────────────────────────────────────────────────

    [[nodiscard]] static std::string strip_dashes(std::string_view name) {
        std::size_t start = 0U;
        while (start < name.size() && name[start] == '-') { ++start; }
        return std::string{name.substr(start)};
    }

    [[nodiscard]] static std::string to_upper(std::string s) noexcept {
        for (char& c : s) {
            // Bounds-safe: only ASCII letters shifted, avoiding UB on char sign.
            if (c >= 'a' && c <= 'z') {
                c = static_cast<char>(c - 'a' + 'A');
            }
        }
        return s;
    }
};

} // namespace migget
