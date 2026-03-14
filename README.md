# migget

**migget** is a modern, header-only C++17 command-line argument parser.  
It is tiny (~1 200 lines), zero-dependency, and written to the
*Ultra-Strict C++ Safety Guide* — RAII, no raw `new`/`delete`,
`std::optional`/`std::variant` over sentinel values, strong exception safety.

---

## Features

| Feature | Details |
|---|---|
| Long options | `--output=file.txt` or `--output file.txt` |
| Short options | `-o file.txt` or `-ofile.txt` |
| Flags | `--verbose` / `-v` |
| Short-flag clusters | `-xvf` |
| Positional arguments | Single and variadic (`std::vector<T>`) |
| Type conversion | `int`, `long`, `unsigned`, `float`, `double`, `bool`, `std::string` |
| Defaults | `.default_value("fast")` |
| Required options | `.required()` |
| Help generation | Auto-formatted, word-wrapped `--help` / `-h` |
| `--` marker | Stops option parsing; rest treated as positionals |
| Exception-based errors | `ParseError` hierarchy |
| Header-only | Just `#include <migget/migget.hpp>` |

---

## Quick start

```cpp
#include <migget/migget.hpp>
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    std::string file;
    int         count   = 1;
    bool        verbose = false;

    migget::Parser p("my_tool", "Does something useful.");
    p.add_option("--file",  "-f").help("Input file").required().store_into(file);
    p.add_option("--count", "-n").help("Repeat count").default_value("1").store_into(count);
    p.add_flag  ("--verbose", "-v").help("Verbose output").store_into(verbose);

    try {
        if (!p.parse(argc, argv)) { return 0; }   // --help was printed
    } catch (const migget::ParseError& e) {
        std::cerr << "error: " << e.what() << '\n' << p.help_text();
        return 1;
    }

    std::cout << "file=" << file << " count=" << count
              << " verbose=" << verbose << '\n';
}
```

---

## Building

migget is header-only; just copy `include/migget/migget.hpp` into your project.

### CMake (FetchContent)

```cmake
include(FetchContent)
FetchContent_Declare(migget GIT_REPOSITORY https://github.com/yourname/migget)
FetchContent_MakeAvailable(migget)
target_link_libraries(my_app PRIVATE migget)
```

### Manual

```bash
g++ -std=c++17 -Ipath/to/migget/include my_app.cpp -o my_app
```

---

## Building tests

```bash
cmake -B build -DMIGGET_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

With sanitizers:

```bash
cmake -B build -DMIGGET_SANITIZERS=ON
cmake --build build && ctest --test-dir build
```

---

## Error types

| Exception | When |
|---|---|
| `migget::MissingRequiredOption` | A `.required()` option absent from argv |
| `migget::MissingOptionValue` | `--opt` given but no value follows |
| `migget::BadValueConversion` | Value cannot be converted to target type |
| `migget::UnknownOption` | Unrecognised `-x` or `--name` token |
| `migget::MissingPositional` | Required positional not supplied |
| `migget::TooManyPositionals` | More positionals than registered slots |

All inherit from `migget::ParseError → std::runtime_error`.

---

## Design notes

* **Zero raw `new`/`delete`** — all storage in `std::vector`, `std::string`, `std::unordered_map`.
* **`std::optional`** for nullable values; `std::variant` avoided where a simple callback suffices.
* **`noexcept`** on all non-throwing paths; move constructors are `noexcept`.
* **`[[nodiscard]]`** on `parse()`, builders, and query methods — cannot silently ignore results.
* **`std::from_chars`** for integral conversion (no locale, no allocation); `istringstream` fallback for floats.
* **Strong exception safety** — partially parsed state is not committed if a conversion throws.
* **`SAFETY:` comments** next to every pointer dereference following the guide's §4.2 convention.

---

## License

MIT — see `LICENSE`.
