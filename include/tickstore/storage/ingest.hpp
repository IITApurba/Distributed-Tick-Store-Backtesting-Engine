#pragma once
// Data loading: CSV import and a deterministic synthetic market generator.
#include <string>
#include <vector>

#include "tickstore/storage/catalog.hpp"

namespace ts::storage {

struct CsvRecord {
    std::string symbol;
    Event event;
};

// Columns: timestamp_ns,symbol,type(T|B|A),side(B|S|-),price,qty
Result<CsvRecord> parse_csv_line(const std::string& line);
// Parses a decimal price into fixed point without going through floating point.
Result<Price> parse_price(const std::string& text);
std::string format_price(Price price);

struct IngestOptions {
    std::uint64_t rows_per_segment = 4'000'000;
    WriterOptions writer;
};

struct IngestStats {
    std::uint64_t rows = 0;
    std::uint64_t segments = 0;
};

Result<IngestStats> ingest_csv(const std::string& path, Catalog& catalog, IngestOptions options);

struct SyntheticOptions {
    std::vector<std::string> symbols = {"AAPL", "MSFT", "NVDA", "AMZN"};
    std::uint64_t events_per_symbol = 250'000;
    std::uint64_t seed = 42;
    Timestamp start_ts = 1'700'000'000'000'000'000;
    Timestamp mean_gap_ns = 1'000'000;
};

Result<IngestStats> generate_synthetic(const SyntheticOptions& synth, Catalog& catalog,
                                       IngestOptions options);

}  // namespace ts::storage
