#ifndef VECTOR4_HPP
#define VECTOR4_HPP

#include "matrix4.hpp"  // ��� ��������� ������� �� ������
#include <cmath>

struct Vector4 {
    float x, y, z, w;

    // ������������
    Vector4();
    Vector4(float x, float y, float z, float w = 1.0f);
    Vector4(const Vector3& v, float w = 1.0f);

    // �������������� ��������� (inline ��� ������������������)
    Vector4 operator+(const Vector4& other) const;
    Vector4 operator-(const Vector4& other) const;
    Vector4 operator*(float scalar) const;
    Vector4 operator/(float scalar) const;

    Vector4& operator+=(const Vector4& other);
    Vector4& operator-=(const Vector4& other);
    Vector4& operator*=(float scalar);
    Vector4& operator/=(float scalar);

    // ����� � ������������ (���������� � .cpp)
    float length() const;
    Vector4 normalized() const;

    // ��������� ������������
    float dot(const Vector4& other) const;

    // �������������� � Vector3
    Vector3 toVector3() const;

    // ������ �� �������
    float& operator[](int index);
    const float& operator[](int index) const;
};

// ��������� ������� �� ������ (��������� inline, ��� ��� ��� ������ �������)
inline Vector4 operator*(const Matrix4& m, const Vector4& v) {
    const float* d = m.ptr();
    return Vector4(
        d[0] * v.x + d[4] * v.y + d[8] * v.z + d[12] * v.w,
        d[1] * v.x + d[5] * v.y + d[9] * v.z + d[13] * v.w,
        d[2] * v.x + d[6] * v.y + d[10] * v.z + d[14] * v.w,
        d[3] * v.x + d[7] * v.y + d[11] * v.z + d[15] * v.w
    );
}

#endif