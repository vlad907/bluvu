// A stand-in for the NDI SDK's header, for a compile check only. It declares the names
// engine/src/io/ndi_sdk.cpp uses and nothing else, and nothing is linked against it.
//
// The engine's NDI code is otherwise compiled only where the SDK is installed, which is the media
// server at a venue: a mistake in it would first show up in an update there. Where the SDK is
// missing (a developer's machine, GitHub's Windows check), CMake compiles that file against this
// header instead (the `ndi_compile_check` target), so it shows up here.
//
// Written by hand from the names in use; when ndi_sdk.cpp starts using another one, add it here.
#pragma once
#include <cstdint>
typedef void* NDIlib_send_instance_t; typedef void* NDIlib_recv_instance_t; typedef void* NDIlib_find_instance_t;
enum NDIlib_FourCC_video_type_e { NDIlib_FourCC_video_type_UYVY, NDIlib_FourCC_video_type_BGRA, NDIlib_FourCC_video_type_BGRX };
enum NDIlib_FourCC_audio_type_e { NDIlib_FourCC_audio_type_FLTP };
enum NDIlib_frame_type_e { NDIlib_frame_type_none, NDIlib_frame_type_video, NDIlib_frame_type_audio };
enum NDIlib_frame_format_type_e { NDIlib_frame_format_type_progressive = 1 };
enum NDIlib_recv_bandwidth_e { NDIlib_recv_bandwidth_audio_only = 10, NDIlib_recv_bandwidth_highest = 100 };
enum NDIlib_recv_color_format_e { NDIlib_recv_color_format_UYVY_BGRA = 3 };
struct NDIlib_source_t { const char* p_ndi_name = nullptr; const char* p_url_address = nullptr; };
struct NDIlib_video_frame_v2_t { int xres = 0, yres = 0; NDIlib_FourCC_video_type_e FourCC = NDIlib_FourCC_video_type_UYVY; int frame_rate_N = 30000, frame_rate_D = 1001; float picture_aspect_ratio = 0;
  NDIlib_frame_format_type_e frame_format_type = NDIlib_frame_format_type_progressive; int64_t timecode = 0; uint8_t* p_data = nullptr; int line_stride_in_bytes = 0; const char* p_metadata = nullptr; int64_t timestamp = 0; };
struct NDIlib_audio_frame_v3_t { int sample_rate = 48000, no_channels = 2, no_samples = 0; int64_t timecode = 0; NDIlib_FourCC_audio_type_e FourCC = NDIlib_FourCC_audio_type_FLTP; uint8_t* p_data = nullptr; int channel_stride_in_bytes = 0; const char* p_metadata = nullptr; int64_t timestamp = 0; };
struct NDIlib_metadata_frame_t { int length = 0; int64_t timecode = 0; char* p_data = nullptr; };
struct NDIlib_send_create_t { const char* p_ndi_name = nullptr; const char* p_groups = nullptr; bool clock_video = true, clock_audio = true; };
struct NDIlib_recv_create_v3_t { NDIlib_source_t source_to_connect_to; NDIlib_recv_color_format_e color_format = NDIlib_recv_color_format_UYVY_BGRA; NDIlib_recv_bandwidth_e bandwidth = NDIlib_recv_bandwidth_highest; bool allow_video_fields = true; const char* p_ndi_recv_name = nullptr; };
struct NDIlib_find_create_t { bool show_local_sources = true; const char* p_groups = nullptr; const char* p_extra_ips = nullptr; };
struct NDIlib_recv_performance_t { int64_t video_frames = 0, audio_frames = 0, metadata_frames = 0; };
bool NDIlib_initialize(); void NDIlib_destroy(); const char* NDIlib_version();
NDIlib_send_instance_t NDIlib_send_create(const NDIlib_send_create_t*); void NDIlib_send_destroy(NDIlib_send_instance_t);
void NDIlib_send_send_video_async_v2(NDIlib_send_instance_t, const NDIlib_video_frame_v2_t*); int NDIlib_send_get_no_connections(NDIlib_send_instance_t, uint32_t);
NDIlib_recv_instance_t NDIlib_recv_create_v3(const NDIlib_recv_create_v3_t*); void NDIlib_recv_destroy(NDIlib_recv_instance_t);
NDIlib_frame_type_e NDIlib_recv_capture_v3(NDIlib_recv_instance_t, NDIlib_video_frame_v2_t*, NDIlib_audio_frame_v3_t*, NDIlib_metadata_frame_t*, uint32_t);
int NDIlib_recv_get_no_connections(NDIlib_recv_instance_t);
void NDIlib_recv_free_video_v2(NDIlib_recv_instance_t, const NDIlib_video_frame_v2_t*); void NDIlib_recv_free_audio_v3(NDIlib_recv_instance_t, const NDIlib_audio_frame_v3_t*);
bool NDIlib_recv_send_metadata(NDIlib_recv_instance_t, const NDIlib_metadata_frame_t*); void NDIlib_recv_get_performance(NDIlib_recv_instance_t, NDIlib_recv_performance_t*, NDIlib_recv_performance_t*);
NDIlib_find_instance_t NDIlib_find_create_v2(const NDIlib_find_create_t*); void NDIlib_find_destroy(NDIlib_find_instance_t); const NDIlib_source_t* NDIlib_find_get_current_sources(NDIlib_find_instance_t, uint32_t*);
