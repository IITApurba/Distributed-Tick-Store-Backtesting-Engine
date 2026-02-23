#pragma once
// Apache Arrow IPC files in and out of the store. Built only with TICKSTORE_WITH_ARROW.
// Schema: symbol utf8, ts timestamp[ns, UTC], price int64 (1e-4 units), qty uint32,
// flags uint8. There is one record batch per block.
#include <string>

#include "tickstore/storage/ingest.hpp"

namespace ts::arrow {

Status export_ipc(const storage::Catalog& catalog, const std::string& symbol, TimeRange range,
                  const std::string& path);

Result<storage::IngestStats> import_ipc(const std::string& path, storage::Catalog& catalog,
                                        storage::IngestOptions options = {});

}  // namespace ts::arrow
