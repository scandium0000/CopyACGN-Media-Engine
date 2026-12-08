#ifndef CME_INTERNAL_MP4_MOVIE_HPP
#define CME_INTERNAL_MP4_MOVIE_HPP

#include "cme/mp4_demux.h"

#include <cstdint>
#include <vector>

namespace cme::internal {

struct Mp4SampleDescriptionData {
    cme_mp4_sample_description_info info{};
    std::vector<std::uint8_t> bytes;
};

struct Mp4TrackData {
    cme_mp4_track_info info{};
    std::vector<cme_mp4_sample_info> samples;
    std::vector<Mp4SampleDescriptionData> sample_descriptions;
};

struct Mp4MovieData {
    cme_mp4_movie_info info{};
    std::vector<Mp4TrackData> tracks;
    std::uint64_t file_size{0U};
    std::uint64_t max_packet_size{0U};
};

cme_status parse_mp4_movie(
    cme_input* input,
    const cme_mp4_box* moov_box,
    const cme_mp4_metadata_options* metadata_options,
    const cme_mp4_demux_options* demux_options,
    bool parse_sample_tables,
    Mp4MovieData& out_movie) noexcept;

} // namespace cme::internal

#endif // CME_INTERNAL_MP4_MOVIE_HPP
