#pragma once

#include <QWidget>

#include <array>
#include <cstdint>

namespace planetcap::ui {

// Widget que dibuja un histograma Mono8 de 256 bins. El controlador le pasa un
// snapshot de los bins en cada actualización (copia del array, sin asignaciones
// dinámicas) y el widget lo pinta en paintEvent().
//
// Thread-safety: debe usarse solo desde el hilo GUI.
class HistogramWidget final : public QWidget {
public:
    explicit HistogramWidget(QWidget* parent = nullptr);

    // Actualiza el histograma mostrado (copia de 256 bins) y programa repintado.
    void setHistogram(const std::array<uint32_t, 256>& bins);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    std::array<uint32_t, 256> bins_{};
    uint32_t max_{0};
};

} // namespace planetcap::ui
