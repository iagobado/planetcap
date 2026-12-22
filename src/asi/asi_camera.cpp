// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "asi_camera.hpp"

#include <ASICamera2.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>

namespace planetcap::asi {

namespace {

ASI_IMG_TYPE to_sdk_img_type(AsiImageFormat format) noexcept {
    switch (format) {
        case AsiImageFormat::Raw8:
            return ASI_IMG_RAW8;
        case AsiImageFormat::Rgb24:
            return ASI_IMG_RGB24;
        case AsiImageFormat::Raw16:
            return ASI_IMG_RAW16;
        case AsiImageFormat::Y8:
            return ASI_IMG_Y8;
        case AsiImageFormat::Unsupported:
            break;
    }
    return ASI_IMG_END;
}

bool supports_format(const ASI_CAMERA_INFO& prop, ASI_IMG_TYPE type) noexcept {
    for (int i = 0; i < 8; ++i) {
        if (prop.SupportedVideoFormat[i] == ASI_IMG_END) {
            break;
        }
        if (prop.SupportedVideoFormat[i] == type) {
            return true;
        }
    }
    return false;
}

camera::PixelFormat pixel_format_for_img(ASI_IMG_TYPE img) noexcept {
    switch (img) {
        case ASI_IMG_RGB24:
            return camera::PixelFormat::RGB24;
        case ASI_IMG_RAW8:
            return camera::PixelFormat::Raw8;
        case ASI_IMG_RAW16:
            return camera::PixelFormat::Raw16;
        case ASI_IMG_Y8:
        default:
            return camera::PixelFormat::Mono8;
    }
}

} // namespace

struct AsiCamera::Impl {
    int id{0};
    ASI_CAMERA_INFO prop{};
};

AsiCamera::AsiCamera(int camera_id) : impl_(std::make_unique<Impl>()) {
    impl_->id = camera_id;
    info_.name = "ZWO ASI";
    const ASI_ERROR_CODE rc = ASIGetCameraProperty(&impl_->prop, camera_id);
    if (rc == ASI_SUCCESS) {
        const char* name = impl_->prop.Name;
        const std::size_t len = ::strnlen(name, sizeof(impl_->prop.Name));
        info_.name.assign(name, len);
        if (impl_->prop.MaxWidth > 0) {
            info_.max_width = static_cast<uint32_t>(impl_->prop.MaxWidth);
        }
        if (impl_->prop.MaxHeight > 0) {
            info_.max_height = static_cast<uint32_t>(impl_->prop.MaxHeight);
        }
        info_.is_color = (impl_->prop.IsColorCam == ASI_TRUE);
        info_.has_st4_port = (impl_->prop.ST4Port == ASI_TRUE);
    }
    roi_ = align_asi_roi(camera::Roi{0, 0, info_.max_width, info_.max_height},
                         info_.max_width, info_.max_height);
}

AsiCamera::~AsiCamera() { close(); }

int AsiCamera::connected_count() noexcept {
    const int count = ASIGetNumOfConnectedCameras();
    return count > 0 ? count : 0;
}

int AsiCamera::camera_id() const noexcept { return impl_->id; }

camera::CameraInfo AsiCamera::info() const { return info_; }

bool AsiCamera::open() {
    if (is_open_) {
        return true;
    }
    if (info_.max_width == 0 || info_.max_height == 0) {
        return false;
    }
    if (ASIOpenCamera(impl_->id) != ASI_SUCCESS) {
        return false;
    }
    if (ASIInitCamera(impl_->id) != ASI_SUCCESS) {
        (void)ASICloseCamera(impl_->id);
        return false;
    }
    is_open_ = true;

    // Formato inicial preferente: Y8 (Mono8) para preview/grabación; si no está
    // soportado se elige RAW8/RGB24/RAW16 en ese orden.
    ASI_IMG_TYPE img = ASI_IMG_END;
    if (supports_format(impl_->prop, ASI_IMG_Y8)) {
        img = ASI_IMG_Y8;
    } else if (supports_format(impl_->prop, ASI_IMG_RAW8)) {
        img = ASI_IMG_RAW8;
    } else if (supports_format(impl_->prop, ASI_IMG_RGB24)) {
        img = ASI_IMG_RGB24;
    } else if (supports_format(impl_->prop, ASI_IMG_RAW16)) {
        img = ASI_IMG_RAW16;
    }
    if (img == ASI_IMG_END) {
        close();
        return false;
    }
    const camera::PixelFormat pf = pixel_format_for_img(img);
    const camera::Roi full = align_asi_roi(camera::Roi{0, 0, info_.max_width, info_.max_height},
                                           info_.max_width, info_.max_height);
    if (full.width == 0 || full.height == 0 || !apply_roi_format(full, pf)) {
        close();
        return false;
    }
    format_ = pf;
    refresh_roi();
    (void)set_exposure_us(exposure_us_);
    (void)set_gain(gain_);
    return true;
}

void AsiCamera::close() {
    stop_capture();
    if (is_open_) {
        (void)ASICloseCamera(impl_->id);
        is_open_ = false;
    }
}

bool AsiCamera::is_open() const { return is_open_; }

bool AsiCamera::apply_roi_format(const camera::Roi& roi, camera::PixelFormat format) {
    const ASI_IMG_TYPE img = to_sdk_img_type(to_asi_format(format));
    if (img == ASI_IMG_END) {
        return false;
    }
    if (ASISetROIFormat(impl_->id, static_cast<int>(roi.width), static_cast<int>(roi.height), 1,
                        img) != ASI_SUCCESS) {
        return false;
    }
    return ASISetStartPos(impl_->id, static_cast<int>(roi.x), static_cast<int>(roi.y)) ==
           ASI_SUCCESS;
}

void AsiCamera::refresh_roi() {
    int w = 0;
    int h = 0;
    int bin = 1;
    ASI_IMG_TYPE img = ASI_IMG_RAW8;
    if (ASIGetROIFormat(impl_->id, &w, &h, &bin, &img) != ASI_SUCCESS) {
        return;
    }
    int x = 0;
    int y = 0;
    if (ASIGetStartPos(impl_->id, &x, &y) == ASI_SUCCESS) {
        roi_.x = x > 0 ? static_cast<uint32_t>(x) : 0U;
        roi_.y = y > 0 ? static_cast<uint32_t>(y) : 0U;
    }
    if (w > 0 && h > 0) {
        roi_.width = static_cast<uint32_t>(w);
        roi_.height = static_cast<uint32_t>(h);
    }
    (void)bin;
    (void)img;
}

bool AsiCamera::set_roi(const camera::Roi& roi) {
    if (!is_open_) {
        return false;
    }
    const camera::Roi aligned =
        align_asi_roi(roi, info_.max_width, info_.max_height);
    if (aligned.width == 0 || aligned.height == 0) {
        return false;
    }
    // ASISetROIFormat exige detener la captura antes de cambiar el ROI.
    const bool was_capturing = capturing_;
    if (was_capturing) {
        (void)ASIStopVideoCapture(impl_->id);
        capturing_ = false;
    }
    bool ok = apply_roi_format(aligned, format_);
    if (ok) {
        refresh_roi();
    }
    if (was_capturing && ASIStartVideoCapture(impl_->id) == ASI_SUCCESS) {
        capturing_ = true;
    } else if (was_capturing) {
        ok = false;
    }
    return ok;
}

camera::Roi AsiCamera::get_roi() const { return roi_; }

bool AsiCamera::set_exposure_us(uint32_t exposure_us) {
    if (!is_open_ || exposure_us == 0) {
        return false;
    }
    const long requested = static_cast<long>(
        std::min<uint32_t>(exposure_us, static_cast<uint32_t>(std::numeric_limits<int32_t>::max())));
    if (ASISetControlValue(impl_->id, ASI_EXPOSURE, requested, ASI_FALSE) != ASI_SUCCESS) {
        return false;
    }
    // El SDK satura al rango real de la cámara: se relee el valor aplicado.
    long actual = requested;
    ASI_BOOL auto_value = ASI_FALSE;
    if (ASIGetControlValue(impl_->id, ASI_EXPOSURE, &actual, &auto_value) == ASI_SUCCESS &&
        actual > 0) {
        exposure_us_ = static_cast<uint32_t>(
            std::min<long>(actual, static_cast<long>(std::numeric_limits<uint32_t>::max())));
    } else {
        exposure_us_ = exposure_us;
    }
    return true;
}

uint32_t AsiCamera::get_exposure_us() const { return exposure_us_; }

bool AsiCamera::set_gain(int32_t gain) {
    if (!is_open_) {
        return false;
    }
    // El SDK ZWO usa ganancia 0..max (sin valores negativos): se satura a 0.
    const long requested = static_cast<long>(std::max<int32_t>(gain, 0));
    if (ASISetControlValue(impl_->id, ASI_GAIN, requested, ASI_FALSE) != ASI_SUCCESS) {
        return false;
    }
    long actual = requested;
    ASI_BOOL auto_value = ASI_FALSE;
    if (ASIGetControlValue(impl_->id, ASI_GAIN, &actual, &auto_value) == ASI_SUCCESS) {
        gain_ = static_cast<int32_t>(
            std::clamp<long>(actual, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()));
    } else {
        gain_ = static_cast<int32_t>(
            std::min<long>(requested, std::numeric_limits<int32_t>::max()));
    }
    return true;
}

int32_t AsiCamera::get_gain() const { return gain_; }

bool AsiCamera::set_pixel_format(camera::PixelFormat format) {
    if (!is_open_) {
        return false;
    }
    const AsiImageFormat asi_format = to_asi_format(format);
    const ASI_IMG_TYPE img = to_sdk_img_type(asi_format);
    if (img == ASI_IMG_END || !supports_format(impl_->prop, img)) {
        return false;
    }
    const bool was_capturing = capturing_;
    if (was_capturing) {
        (void)ASIStopVideoCapture(impl_->id);
        capturing_ = false;
    }
    bool ok = apply_roi_format(roi_, format);
    if (ok) {
        format_ = format;
    } else {
        // Restaura la configuración anterior si el SDK rechazó el cambio.
        (void)apply_roi_format(roi_, format_);
    }
    if (was_capturing && ASIStartVideoCapture(impl_->id) == ASI_SUCCESS) {
        capturing_ = true;
    } else if (was_capturing) {
        ok = false;
    }
    return ok;
}

camera::PixelFormat AsiCamera::get_pixel_format() const { return format_; }

bool AsiCamera::start_capture() {
    if (!is_open_) {
        return false;
    }
    if (capturing_) {
        return true;
    }
    if (ASIStartVideoCapture(impl_->id) != ASI_SUCCESS) {
        return false;
    }
    capturing_ = true;
    return true;
}

void AsiCamera::stop_capture() {
    if (is_open_ && capturing_) {
        (void)ASIStopVideoCapture(impl_->id);
        capturing_ = false;
    }
}

bool AsiCamera::grab_frame(core::FrameHeader& out_header,
                           std::span<uint8_t> out_buffer,
                           uint32_t timeout_ms) {
    if (!is_open_ || !capturing_) {
        return false;
    }
    const std::size_t pixels =
        static_cast<std::size_t>(roi_.width) * static_cast<std::size_t>(roi_.height);
    const uint32_t bpp = bytes_per_pixel(format_);
    if (pixels == 0 || bpp == 0) {
        return false;
    }
    const std::size_t frame_bytes = pixels * bpp;
    if (out_buffer.size() < frame_bytes) {
        return false;
    }
    const int wait_ms = static_cast<int>(
        std::min<uint32_t>(timeout_ms, static_cast<uint32_t>(std::numeric_limits<int>::max())));
    if (ASIGetVideoData(impl_->id, out_buffer.data(), static_cast<long>(frame_bytes), wait_ms) !=
        ASI_SUCCESS) {
        return false;
    }

    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    out_header = core::FrameHeader{
        .sequence_id = ++sequence_id_,
        .timestamp_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now).count(),
        .width = roi_.width,
        .height = roi_.height,
        .bytes_per_pixel = bpp,
    };
    return true;
}

} // namespace planetcap::asi
