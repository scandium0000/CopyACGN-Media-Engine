#include "cme/mpegts.h"

#include "internal/diagnostics.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {
constexpr std::uint64_t kDefaultMaxPackets = 16'777'216ULL;
constexpr std::uint32_t kDefaultMaxPrograms = 256U;
constexpr std::uint32_t kDefaultMaxStreamsPerProgram = 256U;
constexpr std::uint32_t kDefaultMaxTotalStreams = 4'096U;
constexpr std::uint32_t kDefaultMaxPsiSectionSize = 1'024U;
constexpr std::uint32_t kMinimumPsiSectionSize = 12U;

cme_status fail(const cme_status status, const char* message) noexcept {
    return cme::internal::set_diagnostic(status, message);
}

struct Limits {
    std::uint64_t max_packets{kDefaultMaxPackets};
    std::uint32_t max_programs{kDefaultMaxPrograms};
    std::uint32_t max_streams_per_program{kDefaultMaxStreamsPerProgram};
    std::uint32_t max_total_streams{kDefaultMaxTotalStreams};
    std::uint32_t max_psi_section_size{kDefaultMaxPsiSectionSize};
};

struct TsHeader {
    cme_mpegts_packet_info info{};
    std::size_t payload_offset{CME_MPEGTS_PACKET_SIZE};
};

struct Program {
    cme_mpegts_program_info info{};
    std::vector<cme_mpegts_stream_info> streams;
    bool has_pmt_version{false};
};

struct SectionAssembler {
    std::vector<std::uint8_t> pending;
    std::size_t expected_size{0U};
};

struct ContinuityState {
    bool valid{false};
    std::uint8_t counter{0U};
    std::array<std::uint8_t, CME_MPEGTS_PACKET_SIZE> last_packet{};
};

class CursorRestore final {
public:
    CursorRestore(cme_input* input, const std::uint64_t position) noexcept
        : input_(input), position_(position), active_(true) {}
    CursorRestore(const CursorRestore&) = delete;
    CursorRestore& operator=(const CursorRestore&) = delete;
    ~CursorRestore() { if (active_) (void)cme_input_seek(input_, position_); }
    cme_status restore() noexcept {
        if (!active_) return CME_STATUS_OK;
        active_ = false;
        return cme_input_seek(input_, position_);
    }
private:
    cme_input* input_;
    std::uint64_t position_;
    bool active_;
};

cme_status read_exact(cme_input* input, std::uint64_t offset, std::uint8_t* destination,
                      std::uint64_t size) noexcept {
    cme_status status = cme_input_seek(input, offset);
    if (status != CME_STATUS_OK) return status;
    std::uint64_t total = 0U;
    while (total < size) {
        std::uint64_t got = 0U;
        status = cme_input_read(input, destination + total, size - total, &got);
        if (status == CME_STATUS_END_OF_STREAM) {
            return fail(CME_STATUS_IO_ERROR, "unexpected end of Input while reading MPEG-TS");
        }
        if (status != CME_STATUS_OK) return status;
        if (got == 0U || got > size - total) {
            return fail(CME_STATUS_INTERNAL_ERROR, "Input made invalid progress while reading MPEG-TS");
        }
        total += got;
    }
    return CME_STATUS_OK;
}

bool parse_ts_packet(const std::uint8_t* bytes, TsHeader& out) noexcept {
    out = {};
    if (bytes[0] != 0x47U) return false;

    const std::uint8_t b1 = bytes[1];
    const std::uint8_t b2 = bytes[2];
    const std::uint8_t b3 = bytes[3];
    const std::uint8_t afc = static_cast<std::uint8_t>((b3 >> 4U) & 0x03U);
    if (afc == 0U) return false;

    auto& info = out.info;
    info.transport_error_indicator = static_cast<std::uint8_t>((b1 >> 7U) & 1U);
    info.payload_unit_start_indicator = static_cast<std::uint8_t>((b1 >> 6U) & 1U);
    info.transport_priority = static_cast<std::uint8_t>((b1 >> 5U) & 1U);
    info.pid = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(b1 & 0x1FU) << 8U) | b2);
    info.transport_scrambling_control = static_cast<std::uint8_t>((b3 >> 6U) & 0x03U);
    info.adaptation_field_control = afc;
    info.continuity_counter = static_cast<std::uint8_t>(b3 & 0x0FU);
    info.has_adaptation_field = static_cast<std::uint8_t>((afc & 0x02U) != 0U);
    info.has_payload = static_cast<std::uint8_t>((afc & 0x01U) != 0U);

    std::size_t payload_offset = 4U;
    if (info.has_adaptation_field != 0U) {
        const std::size_t adaptation_length = bytes[4];
        if (adaptation_length > 183U) return false;
        if (afc == 2U && adaptation_length != 183U) return false;
        if (afc == 3U && adaptation_length > 182U) return false;
        const std::size_t adaptation_end = 5U + adaptation_length;
        if (adaptation_end > CME_MPEGTS_PACKET_SIZE) return false;
        payload_offset = adaptation_end;

        if (adaptation_length > 0U) {
            const std::uint8_t flags = bytes[5];
            info.discontinuity_indicator = static_cast<std::uint8_t>((flags >> 7U) & 1U);
            info.random_access_indicator = static_cast<std::uint8_t>((flags >> 6U) & 1U);
            std::size_t cursor = 6U;
            const auto need = [&](const std::size_t count) noexcept {
                return cursor <= adaptation_end && count <= adaptation_end - cursor;
            };
            if ((flags & 0x10U) != 0U) {
                if (!need(6U)) return false;
                const std::uint8_t* p = bytes + cursor;
                if ((p[4] & 0x7EU) != 0x7EU) return false;
                info.pcr_base = (static_cast<std::uint64_t>(p[0]) << 25U) |
                                (static_cast<std::uint64_t>(p[1]) << 17U) |
                                (static_cast<std::uint64_t>(p[2]) << 9U) |
                                (static_cast<std::uint64_t>(p[3]) << 1U) |
                                (static_cast<std::uint64_t>(p[4]) >> 7U);
                info.pcr_extension = static_cast<std::uint16_t>(
                    (static_cast<std::uint16_t>(p[4] & 0x01U) << 8U) | p[5]);
                if (info.pcr_extension > 299U) return false;
                info.has_pcr = 1U;
                cursor += 6U;
            }
            if ((flags & 0x08U) != 0U) {
                if (!need(6U)) return false;
                cursor += 6U;
            }
            if ((flags & 0x04U) != 0U) {
                if (!need(1U)) return false;
                ++cursor;
            }
            if ((flags & 0x02U) != 0U) {
                if (!need(1U)) return false;
                const std::size_t private_length = bytes[cursor++];
                if (!need(private_length)) return false;
                cursor += private_length;
            }
            if ((flags & 0x01U) != 0U) {
                if (!need(1U)) return false;
                const std::size_t extension_length = bytes[cursor++];
                if (!need(extension_length)) return false;
                cursor += extension_length;
            }
        }
    }

    out.payload_offset = info.has_payload != 0U ? payload_offset : CME_MPEGTS_PACKET_SIZE;
    info.payload_size = static_cast<std::uint32_t>(
        info.has_payload != 0U ? CME_MPEGTS_PACKET_SIZE - out.payload_offset : 0U);
    return true;
}

std::uint32_t mpeg2_crc32(const std::uint8_t* bytes, const std::size_t size) noexcept {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (std::size_t i = 0U; i < size; ++i) {
        crc ^= static_cast<std::uint32_t>(bytes[i]) << 24U;
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc & 0x80000000U) != 0U
                ? static_cast<std::uint32_t>((crc << 1U) ^ 0x04C11DB7U)
                : static_cast<std::uint32_t>(crc << 1U);
        }
    }
    return crc;
}

std::uint16_t read_pid(const std::uint8_t high, const std::uint8_t low) noexcept {
    return static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(high & 0x1FU) << 8U) | low);
}

} // namespace

struct cme_mpegts_parser {
    Limits limits{};
    cme_mpegts_info info{};
    std::uint64_t file_size{0U};
    std::vector<std::uint8_t> continuity_error_flags;
    std::vector<Program> programs;
    std::unordered_map<std::uint16_t, SectionAssembler> assemblers;
    std::unordered_map<std::uint16_t, ContinuityState> continuity;
    bool has_pat_version{false};
    std::uint16_t transport_stream_id{0U};
    std::uint8_t pat_version{0U};
};

namespace {

std::uint32_t total_streams(const cme_mpegts_parser& parser) noexcept {
    std::uint64_t total = 0U;
    for (const Program& program : parser.programs) total += program.streams.size();
    return static_cast<std::uint32_t>(total);
}

Program* find_program_by_number(cme_mpegts_parser& parser, const std::uint16_t number) noexcept {
    for (Program& program : parser.programs) {
        if (program.info.program_number == number) return &program;
    }
    return nullptr;
}

Program* find_program_by_pmt_pid(cme_mpegts_parser& parser, const std::uint16_t pid) noexcept {
    for (Program& program : parser.programs) {
        if (program.info.pmt_pid == pid) return &program;
    }
    return nullptr;
}

cme_status parse_pat_section(cme_mpegts_parser& parser,
                             const std::vector<std::uint8_t>& section) {
    if (section.size() < 12U || section[0] != 0x00U) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "invalid PAT section size or table id");
    }
    if ((section[1] & 0xF0U) != 0xB0U || (section[5] & 0xC0U) != 0xC0U ||
        mpeg2_crc32(section.data(), section.size()) != 0U) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PAT syntax, reserved bits, or CRC validation failed");
    }
    const std::size_t section_length =
        (static_cast<std::size_t>(section[1] & 0x0FU) << 8U) | section[2];
    if (section_length < 9U || section_length + 3U != section.size() ||
        ((section_length - 9U) % 4U) != 0U) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PAT section length is inconsistent");
    }
    const std::uint16_t tsid = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(section[3]) << 8U) | section[4]);
    const std::uint8_t version = static_cast<std::uint8_t>((section[5] >> 1U) & 0x1FU);
    const std::uint8_t current = static_cast<std::uint8_t>(section[5] & 1U);
    if (current == 0U) return CME_STATUS_OK;
    if (section[6] > section[7]) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PAT section number exceeds last section number");
    }
    if (!parser.has_pat_version || parser.transport_stream_id != tsid || parser.pat_version != version) {
        parser.programs.clear();
        for (auto& entry : parser.assemblers) {
            if (entry.first != 0U) {
                entry.second.pending.clear();
                entry.second.expected_size = 0U;
            }
        }
        parser.has_pat_version = true;
        parser.transport_stream_id = tsid;
        parser.pat_version = version;
    }

    const std::size_t end = section.size() - 4U;
    for (std::size_t cursor = 8U; cursor + 4U <= end; cursor += 4U) {
        if ((section[cursor + 2U] & 0xE0U) != 0xE0U) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PAT program_map_PID reserved bits are invalid");
        }
        const std::uint16_t program_number = static_cast<std::uint16_t>(
            (static_cast<std::uint16_t>(section[cursor]) << 8U) | section[cursor + 1U]);
        const std::uint16_t pmt_pid = read_pid(section[cursor + 2U], section[cursor + 3U]);
        if (program_number == 0U) continue; /* network_PID, not a program map */
        if (pmt_pid < 0x0010U || pmt_pid == CME_MPEGTS_NULL_PID) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PAT assigns a reserved PID as a program_map_PID");
        }
        Program* existing = find_program_by_number(parser, program_number);
        if (existing != nullptr) {
            if (existing->info.pmt_pid != pmt_pid) {
                existing->info.pmt_pid = pmt_pid;
                existing->info.pcr_pid = 0x1FFFU;
                existing->streams.clear();
                existing->has_pmt_version = false;
            }
            continue;
        }
        if (parser.programs.size() >= parser.limits.max_programs) {
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "PAT program count exceeds configured limit");
        }
        Program program{};
        program.info.program_number = program_number;
        program.info.pmt_pid = pmt_pid;
        program.info.pcr_pid = 0x1FFFU;
        program.info.version_number = version;
        program.info.current_next_indicator = current;
        parser.programs.push_back(std::move(program));
    }
    return CME_STATUS_OK;
}

cme_status parse_pmt_section(cme_mpegts_parser& parser, const std::uint16_t pid,
                             const std::vector<std::uint8_t>& section) {
    if (section.size() < 16U || section[0] != 0x02U) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "invalid PMT section size or table id");
    }
    if ((section[1] & 0xF0U) != 0xB0U || (section[5] & 0xC0U) != 0xC0U ||
        mpeg2_crc32(section.data(), section.size()) != 0U) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PMT syntax, reserved bits, or CRC validation failed");
    }
    const std::size_t section_length =
        (static_cast<std::size_t>(section[1] & 0x0FU) << 8U) | section[2];
    if (section_length < 13U || section_length + 3U != section.size()) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PMT section length is inconsistent");
    }
    const std::uint16_t program_number = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(section[3]) << 8U) | section[4]);
    Program* program = find_program_by_pmt_pid(parser, pid);
    if (program == nullptr || program->info.program_number != program_number) return CME_STATUS_OK;

    const std::uint8_t version = static_cast<std::uint8_t>((section[5] >> 1U) & 0x1FU);
    const std::uint8_t current = static_cast<std::uint8_t>(section[5] & 1U);
    if (current == 0U) return CME_STATUS_OK;
    if (section[6] > section[7]) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PMT section number exceeds last section number");
    }
    if (!program->has_pmt_version || program->info.version_number != version) {
        program->streams.clear();
        program->has_pmt_version = true;
    }
    program->info.version_number = version;
    program->info.current_next_indicator = current;
    if ((section[8] & 0xE0U) != 0xE0U || (section[10] & 0xF0U) != 0xF0U) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PMT PCR_PID or program_info_length reserved bits are invalid");
    }
    program->info.pcr_pid = read_pid(section[8], section[9]);
    if (program->info.pcr_pid != CME_MPEGTS_NULL_PID && program->info.pcr_pid < 0x0010U) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PMT assigns a reserved PID as the PCR_PID");
    }

    const std::size_t end = section.size() - 4U;
    const std::size_t program_info_length =
        (static_cast<std::size_t>(section[10] & 0x0FU) << 8U) | section[11];
    std::size_t cursor = 12U;
    if (program_info_length > end - cursor) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PMT program descriptor loop exceeds section bounds");
    }
    cursor += program_info_length;

    while (cursor < end) {
        if (end - cursor < 5U) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "truncated PMT elementary stream entry");
        }
        const std::uint8_t stream_type = section[cursor];
        if ((section[cursor + 1U] & 0xE0U) != 0xE0U || (section[cursor + 3U] & 0xF0U) != 0xF0U) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PMT elementary PID or ES_info_length reserved bits are invalid");
        }
        const std::uint16_t elementary_pid = read_pid(section[cursor + 1U], section[cursor + 2U]);
        if (elementary_pid < 0x0010U || elementary_pid == CME_MPEGTS_NULL_PID) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PMT assigns a reserved PID to an elementary stream");
        }
        const std::size_t es_info_length =
            (static_cast<std::size_t>(section[cursor + 3U] & 0x0FU) << 8U) | section[cursor + 4U];
        cursor += 5U;
        if (es_info_length > end - cursor) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PMT elementary descriptors exceed section bounds");
        }
        cursor += es_info_length;

        bool duplicate = false;
        for (const cme_mpegts_stream_info& stream : program->streams) {
            if (stream.elementary_pid == elementary_pid) {
                if (stream.stream_type != stream_type) {
                    return fail(CME_STATUS_BITSTREAM_ERROR, "PMT repeats an elementary PID with a different stream type");
                }
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            if (program->streams.size() >= parser.limits.max_streams_per_program ||
                total_streams(parser) >= parser.limits.max_total_streams) {
                return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "PMT stream count exceeds configured limit");
            }
            cme_mpegts_stream_info stream{};
            stream.elementary_pid = elementary_pid;
            stream.stream_type = stream_type;
            program->streams.push_back(stream);
        }
    }
    program->info.stream_count = static_cast<std::uint32_t>(program->streams.size());
    return CME_STATUS_OK;
}

cme_status parse_psi_section(cme_mpegts_parser& parser, const std::uint16_t pid,
                             const std::vector<std::uint8_t>& section) {
    if (pid == 0U) return parse_pat_section(parser, section);
    if (find_program_by_pmt_pid(parser, pid) != nullptr) {
        return parse_pmt_section(parser, pid, section);
    }
    return CME_STATUS_OK;
}

cme_status consume_section_bytes(cme_mpegts_parser& parser, const std::uint16_t pid,
                                 SectionAssembler& assembler,
                                 const std::uint8_t* bytes, const std::size_t size) {
    std::size_t cursor = 0U;
    while (cursor < size) {
        if (assembler.pending.empty() && bytes[cursor] == 0xFFU) break; /* PSI stuffing */
        const std::size_t target = assembler.expected_size == 0U ? 3U : assembler.expected_size;
        if (assembler.pending.size() > target) {
            return fail(CME_STATUS_INTERNAL_ERROR, "PSI section assembler exceeded its target size");
        }
        const std::size_t needed = target - assembler.pending.size();
        const std::size_t take = std::min(needed, size - cursor);
        assembler.pending.insert(assembler.pending.end(), bytes + cursor, bytes + cursor + take);
        cursor += take;

        if (assembler.expected_size == 0U && assembler.pending.size() == 3U) {
            const std::size_t section_length =
                (static_cast<std::size_t>(assembler.pending[1] & 0x0FU) << 8U) | assembler.pending[2];
            const std::size_t total_size = section_length + 3U;
            if (section_length < 4U || total_size > parser.limits.max_psi_section_size) {
                assembler.pending.clear();
                assembler.expected_size = 0U;
                return fail(CME_STATUS_BITSTREAM_ERROR, "PSI section length is invalid or exceeds configured limit");
            }
            assembler.expected_size = total_size;
        }
        if (assembler.expected_size != 0U && assembler.pending.size() == assembler.expected_size) {
            const cme_status status = parse_psi_section(parser, pid, assembler.pending);
            assembler.pending.clear();
            assembler.expected_size = 0U;
            if (status != CME_STATUS_OK) return status;
        }
    }
    return CME_STATUS_OK;
}

cme_status feed_psi(cme_mpegts_parser& parser, const std::uint16_t pid,
                    const std::uint8_t* payload, const std::size_t size,
                    const bool payload_unit_start) {
    if (size == 0U) return CME_STATUS_OK;
    SectionAssembler& assembler = parser.assemblers[pid];
    if (payload_unit_start) {
        const std::size_t pointer = payload[0];
        if (pointer > size - 1U) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PSI pointer_field exceeds packet payload");
        }
        if (!assembler.pending.empty()) {
            const cme_status status = consume_section_bytes(
                parser, pid, assembler, payload + 1U, pointer);
            if (status != CME_STATUS_OK) return status;
            if (!assembler.pending.empty()) {
                assembler.pending.clear();
                assembler.expected_size = 0U;
                return fail(CME_STATUS_BITSTREAM_ERROR, "PSI pointer_field did not complete the previous section");
            }
        }
        assembler.pending.clear();
        assembler.expected_size = 0U;
        return consume_section_bytes(
            parser, pid, assembler, payload + 1U + pointer, size - 1U - pointer);
    }
    if (assembler.pending.empty()) return CME_STATUS_OK;
    return consume_section_bytes(parser, pid, assembler, payload, size);
}

bool is_known_psi_pid(const cme_mpegts_parser& parser, const std::uint16_t pid) noexcept {
    if (pid == 0U) return true;
    for (const Program& program : parser.programs) {
        if (program.info.pmt_pid == pid) return true;
    }
    return false;
}

cme_status detect_sync_offset(cme_input* input, const std::uint64_t file_size,
                              std::uint64_t& sync_offset) {
    if (file_size < CME_MPEGTS_PACKET_SIZE) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "input is shorter than one MPEG-TS packet");
    }
    const std::size_t probe_size = static_cast<std::size_t>(
        std::min<std::uint64_t>(file_size, CME_MPEGTS_PACKET_SIZE * 5ULL + 187ULL));
    std::vector<std::uint8_t> probe(probe_size);
    const cme_status probe_status = read_exact(input, 0U, probe.data(), probe.size());
    if (probe_status != CME_STATUS_OK) return probe_status;
    const std::uint64_t max_offset = std::min<std::uint64_t>(187ULL, file_size - CME_MPEGTS_PACKET_SIZE);
    for (std::uint64_t candidate = 0U; candidate <= max_offset; ++candidate) {
        if (probe[static_cast<std::size_t>(candidate)] != 0x47U) continue;
        const std::uint64_t available = (file_size - candidate) / CME_MPEGTS_PACKET_SIZE;
        const std::uint64_t checks = std::min<std::uint64_t>(available, 5ULL);
        bool match = true;
        for (std::uint64_t i = 1U; i < checks; ++i) {
            const std::uint64_t at = candidate + i * CME_MPEGTS_PACKET_SIZE;
            if (at >= probe.size() || probe[static_cast<std::size_t>(at)] != 0x47U) {
                match = false;
                break;
            }
        }
        if (match && (file_size - candidate) % CME_MPEGTS_PACKET_SIZE == 0U) {
            sync_offset = candidate;
            return CME_STATUS_OK;
        }
    }
    return fail(CME_STATUS_BITSTREAM_ERROR, "could not establish 188-byte MPEG-TS packet synchronization");
}

bool duplicate_packet_equivalent(const std::uint8_t* previous,
                                const std::uint8_t* current) noexcept {
    std::array<bool, CME_MPEGTS_PACKET_SIZE> ignored{};
    const std::uint8_t afc = static_cast<std::uint8_t>((current[3] >> 4U) & 0x03U);
    if ((afc & 0x02U) != 0U && current[4] > 0U) {
        std::size_t cursor = 6U;
        const std::uint8_t flags = current[5];
        if ((flags & 0x10U) != 0U) {
            for (std::size_t i = 0U; i < 6U && cursor + i < CME_MPEGTS_PACKET_SIZE; ++i) ignored[cursor + i] = true;
            cursor += 6U;
        }
        if ((flags & 0x08U) != 0U) {
            for (std::size_t i = 0U; i < 6U && cursor + i < CME_MPEGTS_PACKET_SIZE; ++i) ignored[cursor + i] = true;
        }
    }
    for (std::size_t i = 0U; i < CME_MPEGTS_PACKET_SIZE; ++i) {
        if (!ignored[i] && previous[i] != current[i]) return false;
    }
    return true;
}

cme_status scan_stream(cme_mpegts_parser& parser, cme_input* input) {
    std::array<std::uint8_t, CME_MPEGTS_PACKET_SIZE> packet{};
    auto& continuity = parser.continuity;
    parser.continuity_error_flags.clear();
    if (parser.info.packet_count > parser.continuity_error_flags.max_size()) {
        return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "MPEG-TS packet index exceeds addressable memory");
    }
    parser.continuity_error_flags.reserve(static_cast<std::size_t>(parser.info.packet_count));

    for (std::uint64_t index = 0U; index < parser.info.packet_count; ++index) {
        const std::uint64_t offset = parser.info.sync_offset + index * CME_MPEGTS_PACKET_SIZE;
        const cme_status read_status = read_exact(input, offset, packet.data(), packet.size());
        if (read_status != CME_STATUS_OK) return read_status;
        TsHeader header{};
        if (!parse_ts_packet(packet.data(), header)) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "malformed MPEG-TS packet header or adaptation field");
        }
        auto& info = header.info;
        info.packet_index = index;
        info.file_offset = offset;

        bool continuity_error = false;
        if (info.pid != CME_MPEGTS_NULL_PID) {
            ContinuityState& state = continuity[info.pid];
            if (info.discontinuity_indicator != 0U) state.valid = false;
            if (info.has_payload != 0U) {
                bool update_state = !state.valid;
                if (state.valid) {
                    const std::uint8_t expected = static_cast<std::uint8_t>((state.counter + 1U) & 0x0FU);
                    if (info.continuity_counter == state.counter) {
                        if (!duplicate_packet_equivalent(state.last_packet.data(), packet.data())) {
                            continuity_error = true;
                            update_state = true;
                        }
                    } else if (info.continuity_counter == expected) {
                        update_state = true;
                    } else {
                        continuity_error = true;
                        update_state = true;
                    }
                }
                if (update_state) {
                    state.valid = true;
                    state.counter = info.continuity_counter;
                    std::copy(packet.begin(), packet.end(), state.last_packet.begin());
                }
            }
        }
        parser.continuity_error_flags.push_back(static_cast<std::uint8_t>(continuity_error ? 1U : 0U));
        if (continuity_error) ++parser.info.continuity_error_count;

        if (info.transport_error_indicator != 0U || info.transport_scrambling_control != 0U ||
            info.has_payload == 0U || info.payload_size == 0U || !is_known_psi_pid(parser, info.pid)) {
            continue;
        }
        const cme_status psi_status = feed_psi(
            parser, info.pid, packet.data() + header.payload_offset, info.payload_size,
            info.payload_unit_start_indicator != 0U);
        if (psi_status != CME_STATUS_OK) return psi_status;
    }
    parser.info.program_count = static_cast<std::uint32_t>(parser.programs.size());
    parser.info.total_stream_count = total_streams(parser);
    for (Program& program : parser.programs) {
        program.info.stream_count = static_cast<std::uint32_t>(program.streams.size());
    }
    return CME_STATUS_OK;
}

cme_status parse_options(const cme_mpegts_options* options, Limits& limits) noexcept {
    if (options == nullptr) return CME_STATUS_OK;
    if (options->struct_size < sizeof(cme_mpegts_options)) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "MPEG-TS options struct_size is too small");
    }
    if (options->max_packets != 0U) limits.max_packets = options->max_packets;
    if (options->max_programs != 0U) limits.max_programs = options->max_programs;
    if (options->max_streams_per_program != 0U) limits.max_streams_per_program = options->max_streams_per_program;
    if (options->max_total_streams != 0U) limits.max_total_streams = options->max_total_streams;
    if (options->max_psi_section_size != 0U) limits.max_psi_section_size = options->max_psi_section_size;
    if (limits.max_packets == 0U || limits.max_packets > 67'108'864ULL ||
        limits.max_programs == 0U || limits.max_programs > 65'535U ||
        limits.max_streams_per_program == 0U || limits.max_streams_per_program > 8'191U ||
        limits.max_total_streams == 0U || limits.max_total_streams > 1'048'576U ||
        limits.max_psi_section_size < kMinimumPsiSectionSize ||
        limits.max_psi_section_size > kDefaultMaxPsiSectionSize) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "MPEG-TS resource limits are invalid");
    }
    return CME_STATUS_OK;
}

} // namespace

extern "C" CME_API cme_status cme_mpegts_open(
    cme_input* input, const cme_mpegts_options* options, cme_mpegts_parser** out_parser) {
    cme::internal::clear_diagnostic();
    if (out_parser == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_parser must not be null");
    *out_parser = nullptr;
    if (input == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "input must not be null");

    try {
        std::unique_ptr<cme_mpegts_parser> parser(new (std::nothrow) cme_mpegts_parser{});
        if (!parser) return fail(CME_STATUS_OUT_OF_MEMORY, "failed to allocate MPEG-TS parser");
        cme_status status = parse_options(options, parser->limits);
        if (status != CME_STATUS_OK) return status;

        std::uint64_t saved_position = 0U;
        status = cme_input_tell(input, &saved_position);
        if (status != CME_STATUS_OK) return status;
        CursorRestore cursor_restore(input, saved_position);
        status = cme_input_get_size(input, &parser->file_size);
        if (status != CME_STATUS_OK) return status;

        status = detect_sync_offset(input, parser->file_size, parser->info.sync_offset);
        if (status == CME_STATUS_OK) {
            const std::uint64_t aligned_size = parser->file_size - parser->info.sync_offset;
            parser->info.packet_count = aligned_size / CME_MPEGTS_PACKET_SIZE;
            parser->info.packet_size = CME_MPEGTS_PACKET_SIZE;
            if (parser->info.packet_count > parser->limits.max_packets) {
                status = fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "MPEG-TS packet count exceeds configured limit");
            } else {
                status = scan_stream(*parser, input);
            }
        }
        const cme_status restore = cursor_restore.restore();
        if (restore != CME_STATUS_OK) {
            return fail(CME_STATUS_IO_ERROR, "failed to restore Input cursor after MPEG-TS open");
        }
        if (status != CME_STATUS_OK) return status;
        *out_parser = parser.release();
        cme::internal::clear_diagnostic();
        return CME_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return fail(CME_STATUS_OUT_OF_MEMORY, "allocation failed while parsing MPEG-TS");
    } catch (...) {
        return fail(CME_STATUS_INTERNAL_ERROR, "unexpected MPEG-TS parser failure");
    }
}

extern "C" CME_API void cme_mpegts_destroy(cme_mpegts_parser* parser) {
    cme::internal::clear_diagnostic();
    delete parser;
    cme::internal::clear_diagnostic();
}

extern "C" CME_API cme_status cme_mpegts_get_info(
    const cme_mpegts_parser* parser, cme_mpegts_info* out_info) {
    cme::internal::clear_diagnostic();
    if (out_info == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_info must not be null");
    *out_info = {};
    if (parser == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "parser must not be null");
    *out_info = parser->info;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mpegts_get_program_count(
    const cme_mpegts_parser* parser, std::uint32_t* out_count) {
    cme::internal::clear_diagnostic();
    if (out_count == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_count must not be null");
    *out_count = 0U;
    if (parser == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "parser must not be null");
    *out_count = static_cast<std::uint32_t>(parser->programs.size());
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mpegts_get_program(
    const cme_mpegts_parser* parser, const std::uint32_t program_index,
    cme_mpegts_program_info* out_program) {
    cme::internal::clear_diagnostic();
    if (out_program == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_program must not be null");
    *out_program = {};
    if (parser == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "parser must not be null");
    if (program_index >= parser->programs.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "program index is out of range");
    }
    *out_program = parser->programs[program_index].info;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mpegts_get_stream_count(
    const cme_mpegts_parser* parser, const std::uint32_t program_index,
    std::uint32_t* out_count) {
    cme::internal::clear_diagnostic();
    if (out_count == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_count must not be null");
    *out_count = 0U;
    if (parser == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "parser must not be null");
    if (program_index >= parser->programs.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "program index is out of range");
    }
    *out_count = static_cast<std::uint32_t>(parser->programs[program_index].streams.size());
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mpegts_get_stream(
    const cme_mpegts_parser* parser, const std::uint32_t program_index,
    const std::uint32_t stream_index, cme_mpegts_stream_info* out_stream) {
    cme::internal::clear_diagnostic();
    if (out_stream == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_stream must not be null");
    *out_stream = {};
    if (parser == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "parser must not be null");
    if (program_index >= parser->programs.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "program index is out of range");
    }
    const auto& streams = parser->programs[program_index].streams;
    if (stream_index >= streams.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "stream index is out of range");
    }
    *out_stream = streams[stream_index];
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mpegts_read_packet(
    const cme_mpegts_parser* parser, cme_input* input, const std::uint64_t packet_index,
    cme_mpegts_packet_info* out_packet, cme_buffer* payload_destination) {
    cme::internal::clear_diagnostic();
    if (out_packet == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_packet must not be null");
    *out_packet = {};
    if (payload_destination != nullptr) (void)cme_buffer_clear(payload_destination);
    if (parser == nullptr || input == nullptr || payload_destination == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "parser, input, and payload_destination are required");
    }
    if (packet_index >= parser->info.packet_count) {
        return fail(CME_STATUS_OUT_OF_RANGE, "MPEG-TS packet index is out of range");
    }

    std::uint64_t saved_position = 0U;
    std::uint64_t current_size = 0U;
    cme_status status = cme_input_tell(input, &saved_position);
    if (status != CME_STATUS_OK) return status;
    status = cme_input_get_size(input, &current_size);
    if (status != CME_STATUS_OK) return status;
    if (current_size != parser->file_size) {
        return fail(CME_STATUS_INVALID_STATE, "packet Input size differs from the Input used at MPEG-TS open");
    }

    std::array<std::uint8_t, CME_MPEGTS_PACKET_SIZE> bytes{};
    const std::uint64_t offset = parser->info.sync_offset + packet_index * CME_MPEGTS_PACKET_SIZE;
    status = read_exact(input, offset, bytes.data(), bytes.size());
    const cme_status restore = cme_input_seek(input, saved_position);
    if (restore != CME_STATUS_OK) {
        (void)cme_buffer_clear(payload_destination);
        return fail(CME_STATUS_IO_ERROR, "failed to restore Input cursor after MPEG-TS packet read");
    }
    if (status != CME_STATUS_OK) return status;

    TsHeader header{};
    if (!parse_ts_packet(bytes.data(), header)) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "requested MPEG-TS packet is malformed");
    }
    header.info.packet_index = packet_index;
    header.info.file_offset = offset;
    if (packet_index < parser->continuity_error_flags.size()) {
        header.info.continuity_error = parser->continuity_error_flags[static_cast<std::size_t>(packet_index)];
    }
    status = cme_buffer_resize(payload_destination, header.info.payload_size);
    if (status != CME_STATUS_OK) {
        (void)cme_buffer_clear(payload_destination);
        return fail(status, "payload destination cannot hold the MPEG-TS payload");
    }
    if (header.info.payload_size != 0U) {
        std::memcpy(cme_buffer_data(payload_destination),
                    bytes.data() + header.payload_offset, header.info.payload_size);
    }
    *out_packet = header.info;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}
