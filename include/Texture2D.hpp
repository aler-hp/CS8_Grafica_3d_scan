#pragma once

#include <opencv2/core.hpp>

// Wraps one reusable OpenGL texture. The source cv::Mat is converted to RGBA in
// a persistent buffer; the texture storage is recreated only when its size changes.
// release() must be called while the OpenGL context is current.
class Texture2D {
public:
    Texture2D() = default;
    ~Texture2D();

    Texture2D(const Texture2D&) = delete;
    Texture2D& operator=(const Texture2D&) = delete;

    bool upload(const cv::Mat& image);
    void release();

    bool valid() const { return textureId_ != 0; }
    unsigned int id() const { return textureId_; }
    int width() const { return width_; }
    int height() const { return height_; }

private:
    unsigned int textureId_ = 0;
    int width_ = 0;
    int height_ = 0;
    cv::Mat rgbaBuffer_;
};
