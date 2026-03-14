/**
 * @file example.cpp
 * @brief Demonstrates a realistic use of migget.
 *
 * Build:
 *   g++ -std=c++17 -Wall -Wextra -Iinclude examples/example.cpp -o example
 */

#include <migget/migget.hpp>

#include <iostream>
#include <string>
#include <vector>

int main(int argc, char* argv[]) {
    std::string              host;
    int                      port     = 80;
    bool                     verbose  = false;
    bool                     tls      = false;
    std::string              method;
    std::vector<std::string> paths;

    migget::Parser p("http_client",
                     "A tiny HTTP client demonstrating migget argument parsing.");

    p.add_option("--host",    "-H")
        .help("Target hostname or IP address")
        .required()
        .store_into(host);

    p.add_option("--port", "-p")
        .help("TCP port to connect to")
        .default_value("80")
        .meta_var("PORT")
        .store_into(port);

    p.add_flag("--verbose", "-v")
        .help("Print request and response headers")
        .store_into(verbose);

    p.add_flag("--tls", "-s")
        .help("Use TLS (HTTPS)")
        .store_into(tls);

    p.add_option("--method", "-m")
        .help("HTTP method (GET, POST, HEAD …)")
        .default_value("GET")
        .store_into(method);

    p.add_positional("paths")
        .help("One or more URL paths to request")
        .variadic_store_into(paths);

    try {
        if (!p.parse(argc, argv)) {
            // --help was requested; exit cleanly.
            return 0;
        }
    } catch (const migget::ParseError& err) {
        std::cerr << "error: " << err.what() << '\n';
        std::cerr << p.help_text();
        return 1;
    }

    // ── Use parsed values ──────────────────────────────────────────────────
    const std::string scheme = tls ? "https" : "http";
    std::cout << "Parsed arguments:\n";
    std::cout << "  scheme  : " << scheme << '\n';
    std::cout << "  host    : " << host   << '\n';
    std::cout << "  port    : " << port   << '\n';
    std::cout << "  method  : " << method << '\n';
    std::cout << "  verbose : " << (verbose ? "yes" : "no") << '\n';
    if (paths.empty()) {
        std::cout << "  paths   : (none)\n";
    } else {
        for (const auto& path : paths) {
            std::cout << "  path    : " << scheme << "://"
                      << host << ':' << port << path << '\n';
        }
    }
    return 0;
}
