#include "cme/mp4_metadata.h"

#include "internal/diagnostics.hpp"
#include "internal/mp4_movie.hpp"

#include <memory>
#include <new>

struct cme_mp4_movie {
    cme::internal::Mp4MovieData data;
};

extern "C" CME_API cme_status cme_mp4_movie_open(
    cme_input* input,
    const cme_mp4_box* moov_box,
    const cme_mp4_metadata_options* options,
    cme_mp4_movie** out_movie) {
    cme::internal::clear_diagnostic();
    if (out_movie == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "out_movie must not be null");
    }
    *out_movie = nullptr;
    if (input == nullptr || moov_box == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "input and moov_box must not be null");
    }

    try {
        std::unique_ptr<cme_mp4_movie> movie(new (std::nothrow) cme_mp4_movie{});
        if (!movie) {
            return cme::internal::set_diagnostic(CME_STATUS_OUT_OF_MEMORY, "failed to allocate MP4 movie");
        }
        const cme_status status = cme::internal::parse_mp4_movie(
            input, moov_box, options, nullptr, false, movie->data);
        if (status != CME_STATUS_OK) return status;
        *out_movie = movie.release();
        cme::internal::clear_diagnostic();
        return CME_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return cme::internal::set_diagnostic(CME_STATUS_OUT_OF_MEMORY, "failed to initialize MP4 movie");
    } catch (...) {
        return cme::internal::set_diagnostic(CME_STATUS_INTERNAL_ERROR, "unexpected MP4 movie initialization failure");
    }
}

extern "C" CME_API void cme_mp4_movie_destroy(cme_mp4_movie* movie) {
    cme::internal::clear_diagnostic();
    delete movie;
    cme::internal::clear_diagnostic();
}

extern "C" CME_API cme_status cme_mp4_movie_get_info(
    const cme_mp4_movie* movie,
    cme_mp4_movie_info* out_info) {
    cme::internal::clear_diagnostic();
    if (out_info == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "out_info must not be null");
    }
    *out_info = {};
    if (movie == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "movie must not be null");
    }
    *out_info = movie->data.info;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_movie_get_track(
    const cme_mp4_movie* movie,
    const uint32_t track_index,
    cme_mp4_track_info* out_track) {
    cme::internal::clear_diagnostic();
    if (out_track == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "out_track must not be null");
    }
    *out_track = {};
    if (movie == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "movie must not be null");
    }
    if (track_index >= movie->data.tracks.size()) {
        return cme::internal::set_diagnostic(CME_STATUS_OUT_OF_RANGE, "track index is out of range");
    }
    *out_track = movie->data.tracks[track_index].info;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}
