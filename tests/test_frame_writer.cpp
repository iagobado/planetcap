// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/core/frame_writer.hpp"
#include "planetcap/core/null_writer.hpp"
#include "planetcap/core/ser_writer.hpp"

#include <filesystem>
#include <gtest/gtest.h>
#include <vector>

using namespace planetcap::core;

TEST(NullWriterTest, DiscardsFramesAndCounts) {
    NullWriter writer;
    EXPECT_TRUE(writer.is_open());
    EXPECT_EQ(writer.frame_count(), 0U);

    FrameHeader header{};
    header.width = 4;
    header.height = 4;
    header.bytes_per_pixel = 1;
    std::vector<uint8_t> payload(16, 7);

    EXPECT_TRUE(writer.write_frame(header, payload));
    EXPECT_TRUE(writer.write_frame(header, payload));
    EXPECT_EQ(writer.frame_count(), 2U);

    writer.close();
    EXPECT_FALSE(writer.is_open());
    EXPECT_FALSE(writer.write_frame(header, payload));
    EXPECT_EQ(writer.frame_count(), 2U);

    EXPECT_TRUE(writer.open("ignored.ser", 4, 4, 8, SerColorId::Mono));
    EXPECT_TRUE(writer.is_open());
    EXPECT_EQ(writer.frame_count(), 0U);
}

TEST(FrameWriterInterfaceTest, SerWriterUsableViaInterface) {
    const std::string path = "test_frame_writer_iface.ser";
    std::filesystem::remove(path);

    SerWriter ser;
    IFrameWriter* writer = &ser; // Uso polimórfico a través de la interfaz.
    ASSERT_TRUE(writer->open(path, 2, 2, 8, SerColorId::Mono));

    FrameHeader header{};
    header.width = 2;
    header.height = 2;
    header.bytes_per_pixel = 1;
    std::vector<uint8_t> payload(4, 220);
    writer->reserve_frames(4);
    EXPECT_TRUE(writer->write_frame(header, payload));
    EXPECT_EQ(writer->frame_count(), 1U);
    writer->close();
    EXPECT_FALSE(writer->is_open());

    EXPECT_GT(std::filesystem::file_size(path), 0U);
    std::filesystem::remove(path);
}
