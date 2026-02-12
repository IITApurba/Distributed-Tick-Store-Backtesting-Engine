#include "tickstore/arrow/export.hpp"

#include <array>
#include <memory>

namespace ts::arrow {
namespace {

constexpr int kColumns = 4;

struct Column {
    const char* format;
    const char* name;
};
// Arrow format strings: nanosecond UTC timestamp, int64, uint32, uint8.
constexpr Column kLayout[kColumns] = {
    {"tsn:UTC", "ts"}, {"l", "price"}, {"I", "qty"}, {"C", "flags"}};

struct SchemaHolder {
    std::array<ArrowSchema, kColumns> children{};
    std::array<ArrowSchema*, kColumns> pointers{};
};

// Children own a shared reference, so a consumer may move one out and release it later.
struct ArrayHolder {
    EventBatch batch;
    std::array<ArrowArray, kColumns> children{};
    std::array<ArrowArray*, kColumns> pointers{};
    std::array<std::array<const void*, 2>, kColumns> buffers{};
    const void* struct_buffers[1] = {nullptr};
};

void release_child_schema(ArrowSchema* s) { s->release = nullptr; }

void release_schema(ArrowSchema* s) {
    auto* holder = static_cast<SchemaHolder*>(s->private_data);
    for (auto& child : holder->children) {
        if (child.release != nullptr) child.release(&child);
    }
    delete holder;
    s->release = nullptr;
}

void release_child_array(ArrowArray* a) {
    delete static_cast<std::shared_ptr<ArrayHolder>*>(a->private_data);
    a->release = nullptr;
}

void release_array(ArrowArray* a) {
    auto* owner = static_cast<std::shared_ptr<ArrayHolder>*>(a->private_data);
    for (auto& child : (*owner)->children) {
        if (child.release != nullptr) child.release(&child);
    }
    delete owner;
    a->release = nullptr;
}

}  // namespace

Status export_batch(EventBatch batch, ArrowSchema* schema, ArrowArray* array) {
    if (schema == nullptr || array == nullptr) return Status::invalid("null output");

    auto schema_holder = std::make_unique<SchemaHolder>();
    for (int i = 0; i < kColumns; ++i) {
        schema_holder->children[i] = ArrowSchema{kLayout[i].format, kLayout[i].name, nullptr, 0,
                                                 0, nullptr, nullptr, release_child_schema,
                                                 nullptr};
        schema_holder->pointers[i] = &schema_holder->children[i];
    }
    *schema = ArrowSchema{"+s", "", nullptr, 0, kColumns, schema_holder->pointers.data(),
                          nullptr, release_schema, schema_holder.get()};
    schema_holder.release();

    auto holder = std::make_shared<ArrayHolder>();
    holder->batch = std::move(batch);
    const auto length = static_cast<int64_t>(holder->batch.size());
    const void* data[kColumns] = {holder->batch.ts.data(), holder->batch.price.data(),
                                  holder->batch.qty.data(), holder->batch.flags.data()};
    for (int i = 0; i < kColumns; ++i) {
        holder->buffers[i] = {nullptr, data[i]};  // no validity bitmap: no nulls
        holder->children[i] = ArrowArray{length, 0, 0, 2, 0, holder->buffers[i].data(), nullptr,
                                         nullptr, release_child_array,
                                         new std::shared_ptr<ArrayHolder>(holder)};
        holder->pointers[i] = &holder->children[i];
    }
    *array = ArrowArray{length, 0, 0, 1, kColumns, holder->struct_buffers,
                        holder->pointers.data(), nullptr, release_array,
                        new std::shared_ptr<ArrayHolder>(holder)};
    return Status::ok();
}

}  // namespace ts::arrow
