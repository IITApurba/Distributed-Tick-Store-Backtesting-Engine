#include "tickstore/arrow/arrow_io.hpp"

#include <arrow/api.h>
#include <arrow/io/file.h>
#include <arrow/ipc/api.h>

#include <memory>

#include "tickstore/query/cursor.hpp"

namespace ts::arrow {
namespace {

Status from_arrow(const ::arrow::Status& s) {
    return s.ok() ? Status::ok() : Status::io("arrow: " + s.ToString());
}

std::shared_ptr<::arrow::Schema> tick_schema() {
    return ::arrow::schema({
        ::arrow::field("symbol", ::arrow::utf8(), false),
        ::arrow::field("ts", ::arrow::timestamp(::arrow::TimeUnit::NANO, "UTC"), false),
        ::arrow::field("price", ::arrow::int64(), false),
        ::arrow::field("qty", ::arrow::uint32(), false),
        ::arrow::field("flags", ::arrow::uint8(), false),
    });
}

class BatchBuilder {
public:
    BatchBuilder()
        : ts_(::arrow::timestamp(::arrow::TimeUnit::NANO, "UTC"),
              ::arrow::default_memory_pool()) {}

    ::arrow::Status append(const std::string& symbol, const Event& e) {
        ARROW_RETURN_NOT_OK(symbol_.Append(symbol));
        ARROW_RETURN_NOT_OK(ts_.Append(e.ts));
        ARROW_RETURN_NOT_OK(price_.Append(e.price));
        ARROW_RETURN_NOT_OK(qty_.Append(e.qty));
        return flags_.Append(e.flags);
    }
    std::int64_t rows() const { return ts_.length(); }

    ::arrow::Status flush(::arrow::ipc::RecordBatchWriter& writer) {
        const std::int64_t n = rows();
        if (n == 0) return ::arrow::Status::OK();
        std::vector<std::shared_ptr<::arrow::Array>> columns(5);
        ARROW_RETURN_NOT_OK(symbol_.Finish(&columns[0]));
        ARROW_RETURN_NOT_OK(ts_.Finish(&columns[1]));
        ARROW_RETURN_NOT_OK(price_.Finish(&columns[2]));
        ARROW_RETURN_NOT_OK(qty_.Finish(&columns[3]));
        ARROW_RETURN_NOT_OK(flags_.Finish(&columns[4]));
        return writer.WriteRecordBatch(*::arrow::RecordBatch::Make(tick_schema(), n, columns));
    }

private:
    ::arrow::StringBuilder symbol_;
    ::arrow::TimestampBuilder ts_;
    ::arrow::Int64Builder price_;
    ::arrow::UInt32Builder qty_;
    ::arrow::UInt8Builder flags_;
};

}  // namespace

Status export_ipc(const storage::Catalog& catalog, const std::string& symbol, TimeRange range,
                  const std::string& path) {
    auto sink = ::arrow::io::FileOutputStream::Open(path);
    if (!sink.ok()) return from_arrow(sink.status());
    auto writer = ::arrow::ipc::MakeFileWriter(*sink, tick_schema());
    if (!writer.ok()) return from_arrow(writer.status());

    auto backend = io::make_default_backend();
    query::ScanOptions scan;
    scan.range = range;
    query::SymbolCursor cursor(catalog, symbol, 0, *backend, scan);
    BatchBuilder builder;
    Event e;
    while (cursor.next(e)) {
        TS_RETURN_IF_ERROR(from_arrow(builder.append(symbol, e)));
        if (builder.rows() >= 65'536) TS_RETURN_IF_ERROR(from_arrow(builder.flush(**writer)));
    }
    TS_RETURN_IF_ERROR(cursor.status());
    TS_RETURN_IF_ERROR(from_arrow(builder.flush(**writer)));
    TS_RETURN_IF_ERROR(from_arrow((*writer)->Close()));
    return from_arrow((*sink)->Close());
}

Result<storage::IngestStats> import_ipc(const std::string& path, storage::Catalog& catalog,
                                        storage::IngestOptions options) {
    auto file = ::arrow::io::ReadableFile::Open(path);
    if (!file.ok()) return from_arrow(file.status());
    auto reader = ::arrow::ipc::RecordBatchFileReader::Open(*file);
    if (!reader.ok()) return from_arrow(reader.status());
    if (!(*reader)->schema()->Equals(*tick_schema(), /*check_metadata=*/false)) {
        return Status::invalid("unexpected Arrow schema in " + path);
    }

    storage::SegmentWriter writer(options.writer);
    storage::IngestStats stats;
    const auto flush = [&]() -> Status {
        if (writer.rows() == 0) return Status::ok();
        TS_RETURN_IF_ERROR(catalog.commit(writer));
        ++stats.segments;
        return Status::ok();
    };
    for (int i = 0; i < (*reader)->num_record_batches(); ++i) {
        auto loaded = (*reader)->ReadRecordBatch(i);
        if (!loaded.ok()) return from_arrow(loaded.status());
        const auto& batch = **loaded;
        TS_RETURN_IF_ERROR(from_arrow(batch.ValidateFull()));
        for (int c = 0; c < batch.num_columns(); ++c) {
            if (batch.column(c)->null_count() != 0) return Status::invalid("nulls in " + path);
        }
        const auto symbol = std::static_pointer_cast<::arrow::StringArray>(batch.column(0));
        const auto time = std::static_pointer_cast<::arrow::TimestampArray>(batch.column(1));
        const auto price = std::static_pointer_cast<::arrow::Int64Array>(batch.column(2));
        const auto qty = std::static_pointer_cast<::arrow::UInt32Array>(batch.column(3));
        const auto flags = std::static_pointer_cast<::arrow::UInt8Array>(batch.column(4));
        for (std::int64_t row = 0; row < batch.num_rows(); ++row) {
            const Event e{time->Value(row), price->Value(row), qty->Value(row), 0,
                          flags->Value(row)};
            TS_RETURN_IF_ERROR(writer.append(symbol->GetString(row), e));
            ++stats.rows;
            if (writer.rows() >= options.rows_per_segment) TS_RETURN_IF_ERROR(flush());
        }
    }
    TS_RETURN_IF_ERROR(flush());
    return stats;
}

}  // namespace ts::arrow
