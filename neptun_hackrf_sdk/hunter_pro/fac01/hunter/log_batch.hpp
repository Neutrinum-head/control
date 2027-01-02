#pragma once
#include <cstdint>
#include <cstddef>

// Pre-integration model: single owner, serialized batches. No FatFs or RF calls.
// Backend contract: seek_verified(offset) must verify the same session file
// and length; write returns exact byte count; sync is the durable ACK;
// rollback_verified truncates uncommitted tail and syncs it, or fails closed.
namespace neptun_f89 {
enum class BatchResult : uint8_t { committed, invalid, write_failed, sync_failed, recovery_required };
struct BatchJournal {
    uint32_t committed_end = 0;
    uint32_t committed_rows = 0;
    bool recovery_required = false;
    template<class Backend>
    BatchResult append(Backend& io, const char* bytes, uint32_t n, uint32_t rows) {
        if (recovery_required) return BatchResult::recovery_required;
        if (!bytes || !n || !rows || n > UINT32_MAX-committed_end || rows > UINT32_MAX-committed_rows)
            return BatchResult::invalid;
        if (!io.seek_verified(committed_end)) {
            recovery_required=true; return BatchResult::recovery_required;
        }
        // The caller retains the exact batch until committed; this function
        // never mutates, clears, or copies the caller's pending buffer.
        uint32_t written=0;
        const bool wrote=io.write(bytes,n,written);
        if (!wrote || written!=n) {
            if (!io.rollback_verified(committed_end)) recovery_required=true;
            return recovery_required ? BatchResult::recovery_required : BatchResult::write_failed;
        }
        if (!io.sync()) {
            if (!io.rollback_verified(committed_end)) recovery_required=true;
            return recovery_required ? BatchResult::recovery_required : BatchResult::sync_failed;
        }
        committed_end+=n; committed_rows+=rows;
        return BatchResult::committed;
    }
};
}
