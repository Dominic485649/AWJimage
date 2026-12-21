#pragma once
// Include after sdk_internal.h and import awj.config.
namespace awj_sdk {
awj_status encode_frame(awj_context&, const awj_frame&, const awj_encode_options&,
                        const awj::AppConfig&, awj_result&, awj::compat::stop_token);
awj_status transcode_bytes(awj_context&, uint32_t, const uint8_t*, uint64_t, bool,
                           const awj_encode_options&, const awj::AppConfig&, bool, awj_result&, awj::compat::stop_token);
}
