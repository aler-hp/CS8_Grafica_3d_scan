#include "Texture2D.hpp"

#include <glad/glad.h>

#include <opencv2/imgproc.hpp>

Texture2D::~Texture2D()
{
    release();
}

bool Texture2D::upload(const cv::Mat& image)
{
    if (image.empty() || image.depth() != CV_8U) {
        return false;
    }

    int conversion = -1;
    switch (image.channels()) {
    case 1:
        conversion = cv::COLOR_GRAY2RGBA;
        break;
    case 3:
        conversion = cv::COLOR_BGR2RGBA;
        break;
    case 4:
        conversion = cv::COLOR_BGRA2RGBA;
        break;
    default:
        return false;
    }

    cv::cvtColor(image, rgbaBuffer_, conversion);
    if (rgbaBuffer_.empty() || rgbaBuffer_.type() != CV_8UC4) {
        return false;
    }

    // OpenGL expects tightly packed rows unless GL_UNPACK_ROW_LENGTH is set.
    // cvtColor normally produces continuous data, but clone in the rare case it did not.
    if (!rgbaBuffer_.isContinuous()) {
        rgbaBuffer_ = rgbaBuffer_.clone();
    }

    if (textureId_ == 0) {
        glGenTextures(1, &textureId_);
        if (textureId_ == 0) {
            return false;
        }
    }

    while (glGetError() != GL_NO_ERROR) {
        // Clear stale errors so the result below belongs to this upload.
    }

    glBindTexture(GL_TEXTURE_2D, textureId_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    const int width = rgbaBuffer_.cols;
    const int height = rgbaBuffer_.rows;

    if (width != width_ || height != height_) {
        glTexImage2D(
            GL_TEXTURE_2D,
            0,
            GL_RGBA8,
            width,
            height,
            0,
            GL_RGBA,
            GL_UNSIGNED_BYTE,
            rgbaBuffer_.data);

        width_ = width;
        height_ = height;

        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    } else {
        glTexSubImage2D(
            GL_TEXTURE_2D,
            0,
            0,
            0,
            width,
            height,
            GL_RGBA,
            GL_UNSIGNED_BYTE,
            rgbaBuffer_.data);
    }

    glBindTexture(GL_TEXTURE_2D, 0);

    if (glGetError() != GL_NO_ERROR) {
        release();
        return false;
    }

    return true;
}

void Texture2D::release()
{
    if (textureId_ != 0) {
        glDeleteTextures(1, &textureId_);
        textureId_ = 0;
    }

    width_ = 0;
    height_ = 0;
    rgbaBuffer_.release();
}
