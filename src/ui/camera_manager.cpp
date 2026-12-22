// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "camera_manager.hpp"

#include "planetcap/camera/mock_camera.hpp"
#include "planetcap/core/mount_guider.hpp"

#ifdef PLANETCAP_HAS_ZWO_ASI
#include "asi_camera.hpp"
#include "asi_st4_guider.hpp"
#endif

#include <algorithm>
#include <utility>

namespace planetcap::ui {

namespace {

constexpr uint32_t kMockWidth = 640;
constexpr uint32_t kMockHeight = 480;

std::size_t mock_frame_bytes() noexcept {
    // 3 bytes por píxel: la MockCamera puede entregar RGB24 en caliente.
    return static_cast<std::size_t>(kMockWidth) * kMockHeight * 3U;
}

} // namespace

CameraManager::CameraManager()
    : mock_(std::make_unique<camera::MockCamera>(kMockWidth, kMockHeight)) {
    const camera::CameraInfo mock_info = mock_->info();
    max_frame_bytes_ = mock_frame_bytes();
    descriptors_.push_back(CameraDescriptor{mock_info.name, mock_info.max_width,
                                            mock_info.max_height, false,
                                            mock_info.has_st4_port, true});

#ifdef PLANETCAP_HAS_ZWO_ASI
    const int count = asi::AsiCamera::connected_count();
    for (int i = 0; i < count; ++i) {
        auto cam = std::make_unique<asi::AsiCamera>(i);
        const camera::CameraInfo info = cam->info();
        const camera::Roi aligned = asi::align_asi_roi(
            camera::Roi{0, 0, info.max_width, info.max_height}, info.max_width, info.max_height);
        const std::size_t frame_bytes =
            static_cast<std::size_t>(aligned.width) * aligned.height * 3U;
        max_frame_bytes_ = std::max(max_frame_bytes_, frame_bytes);
        descriptors_.push_back(CameraDescriptor{info.name, info.max_width, info.max_height,
                                                true, info.has_st4_port, true});
        asi_cameras_.push_back(std::move(cam));
    }
#endif

    (void)open_index(0, nullptr);
}

CameraManager::~CameraManager() { close_current(); }

camera::ICamera* CameraManager::camera_at(std::size_t index) noexcept {
    if (index == 0) {
        return mock_.get();
    }
#ifdef PLANETCAP_HAS_ZWO_ASI
    const std::size_t asi_index = index - 1U;
    if (asi_index < asi_cameras_.size()) {
        return asi_cameras_[asi_index].get();
    }
#endif
    return nullptr;
}

camera::ICamera* CameraManager::current() noexcept { return camera_at(current_); }

camera::CameraInfo CameraManager::current_info() const {
    camera::ICamera* cam = const_cast<CameraManager*>(this)->current();
    return cam != nullptr ? cam->info() : camera::CameraInfo{};
}

camera::MockCamera* CameraManager::current_mock() noexcept {
    return current_ == 0 ? mock_.get() : nullptr;
}

core::IMountGuider* CameraManager::st4_guider() noexcept {
#ifdef PLANETCAP_HAS_ZWO_ASI
    return st4_guider_.get();
#else
    return nullptr;
#endif
}

void CameraManager::setup_st4_for(std::size_t index) {
#ifdef PLANETCAP_HAS_ZWO_ASI
    st4_guider_.reset();
    if (index == 0 || index >= descriptors_.size()) {
        return;
    }
    const CameraDescriptor& desc = descriptors_[index];
    if (!desc.is_asi || !desc.has_st4_port) {
        return;
    }
    const std::size_t asi_index = index - 1U;
    if (asi_index < asi_cameras_.size()) {
        st4_guider_ = std::make_unique<asi::AsiSt4Guider>(asi_cameras_[asi_index]->camera_id());
    }
#else
    (void)index;
#endif
}

bool CameraManager::open_index(std::size_t index, std::string* error) {
    if (index >= descriptors_.size()) {
        if (error != nullptr) {
            *error = "Cámara fuera de rango";
        }
        return false;
    }
    const CameraDescriptor& desc = descriptors_[index];
    if (!desc.fits_buffers) {
        if (error != nullptr) {
            *error = "El buffer de captura es demasiado pequeño para " + desc.name +
                     " (reinicia PlanetCap)";
        }
        return false;
    }

    if (index == current_) {
        camera::ICamera* cam = camera_at(index);
        if (cam != nullptr && cam->is_open()) {
            if (!cam->start_capture()) {
                if (error != nullptr) {
                    *error = "No se pudo iniciar la captura en " + desc.name;
                }
                return false;
            }
            setup_st4_for(index);
            return true;
        }
    }

    const std::size_t previous = current_;
    close_current();

    camera::ICamera* target = camera_at(index);
    bool ok = false;
    if (target != nullptr) {
        ok = target->open() && target->start_capture();
        if (!ok) {
            target->close();
        }
    }
    if (!ok) {
        if (error != nullptr) {
            *error = "No se pudo abrir " + desc.name;
        }
        // Restaurar la cámara anterior (mejor esfuerzo).
        if (camera::ICamera* prev = camera_at(previous);
            prev != nullptr && prev != target && prev->open() && prev->start_capture()) {
            current_ = previous;
            setup_st4_for(previous);
        }
        return false;
    }

    current_ = index;
    setup_st4_for(index);
    return true;
}

void CameraManager::close_current() {
#ifdef PLANETCAP_HAS_ZWO_ASI
    // Primero el guiador ST4: su destructor une el worker y deja de pulsar la
    // cámara ANTES de cerrarla.
    st4_guider_.reset();
#endif
    if (camera::ICamera* cam = camera_at(current_); cam != nullptr && cam->is_open()) {
        cam->stop_capture();
        cam->close();
    }
}

bool CameraManager::refresh(std::string* error) {
#ifdef PLANETCAP_HAS_ZWO_ASI
    const int count = asi::AsiCamera::connected_count();
    const std::size_t total = 1U + static_cast<std::size_t>(count < 0 ? 0 : count);
    if (total < descriptors_.size()) {
        if (current_ >= total) {
            if (error != nullptr) {
                *error = "La cámara activa se ha desconectado; reinicia PlanetCap";
            }
            return false;
        }
        descriptors_.resize(total);
        asi_cameras_.resize(total - 1U);
    } else if (total > descriptors_.size()) {
        for (std::size_t i = descriptors_.size() - 1U; i < total - 1U; ++i) {
            auto cam = std::make_unique<asi::AsiCamera>(static_cast<int>(i));
            const camera::CameraInfo info = cam->info();
            const camera::Roi aligned = asi::align_asi_roi(
                camera::Roi{0, 0, info.max_width, info.max_height}, info.max_width,
                info.max_height);
            const std::size_t frame_bytes =
                static_cast<std::size_t>(aligned.width) * aligned.height * 3U;
            CameraDescriptor desc{info.name, info.max_width, info.max_height, true,
                                  info.has_st4_port, frame_bytes <= max_frame_bytes_};
            descriptors_.push_back(std::move(desc));
            asi_cameras_.push_back(std::move(cam));
        }
    }
#else
    (void)error;
#endif
    return true;
}

} // namespace planetcap::ui
