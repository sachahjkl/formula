// Real C11 shared library compiled with `clang -shared -fPIC -o libmockraylib.so`
// to verify Formula's AMD64 SysV struct-by-value ABI and dynamic ELF loader
// against clang's native C ABI bit-for-bit.
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef struct Color {
    unsigned char r;
    unsigned char g;
    unsigned char b;
    unsigned char a;
} Color;

typedef struct Vector2 {
    float x;
    float y;
} Vector2;

typedef struct Vector3 {
    float x;
    float y;
    float z;
} Vector3;

typedef struct Rectangle {
    float x;
    float y;
    float width;
    float height;
} Rectangle;

typedef struct GlyphInfo {
    int value;
    float advance;
    long long offset;
} GlyphInfo;

typedef struct TimerSample {
    long long ticks;
    double seconds;
} TimerSample;

typedef struct FloatTag {
    double value;
    long long tag;
} FloatTag;

typedef struct Texture2D {
    unsigned int id;
    int width;
    int height;
    int mipmaps;
    int format;
} Texture2D;

static int state_flags = 0;

void InitWindow(int width, int height, const char *title) {
    if (width == 1280 && height == 720 && title != NULL && strcmp(title, "Formula Raylib PoC") == 0) {
        state_flags |= 1;
    }
}

void ClearBackground(Color color) {
    if (color.r == 24 && color.g == 36 && color.b == 48 && color.a == 255) {
        state_flags |= 2;
    }
}

void DrawRectangleRec(Rectangle rec, Color color) {
    if (rec.x == 10.5f && rec.y == 20.25f && rec.width == 100.0f && rec.height == 50.5f &&
        color.r == 200 && color.g == 100 && color.b == 50 && color.a == 255) {
        state_flags |= 4;
    }
}

bool CheckCollisionPointRec(Vector2 point, Rectangle rec) {
    return (point.x >= rec.x) && (point.x < (rec.x + rec.width)) &&
           (point.y >= rec.y) && (point.y < (rec.y + rec.height));
}

Vector2 Vector2Add(Vector2 v1, Vector2 v2) {
    Vector2 result = { v1.x + v2.x, v1.y + v2.y };
    return result;
}

Vector3 Vector3CrossProduct(Vector3 v1, Vector3 v2) {
    Vector3 result = {
        v1.y * v2.z - v1.z * v2.y,
        v1.z * v2.x - v1.x * v2.z,
        v1.x * v2.y - v1.y * v2.x
    };
    return result;
}

Color ColorAlpha(Color color, float alpha) {
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    Color result = { color.r, color.g, color.b, (unsigned char)(255.0f * alpha) };
    return result;
}

Texture2D LoadTextureStub(unsigned int id, int width, int height, int mipmaps, int format) {
    Texture2D result = { id, width, height, mipmaps, format };
    return result;
}

int DrawTextureRec(Texture2D texture, Rectangle source, Vector2 position, Color tint) {
    int ok = (texture.id == 42u && texture.width == 512 && texture.height == 256 &&
              texture.mipmaps == 4 && texture.format == 7 &&
              source.x == 0.0f && source.y == 16.0f && source.width == 64.0f && source.height == 32.0f &&
              position.x == 120.5f && position.y == 240.25f &&
              tint.r == 250 && tint.g == 240 && tint.b == 230 && tint.a == 220);
    return ok ? 1337 : -1;
}

Rectangle GetCollisionRec(Rectangle rec1, Rectangle rec2) {
    float left = rec1.x > rec2.x ? rec1.x : rec2.x;
    float right1 = rec1.x + rec1.width;
    float right2 = rec2.x + rec2.width;
    float right = right1 < right2 ? right1 : right2;
    float top = rec1.y > rec2.y ? rec1.y : rec2.y;
    float bottom1 = rec1.y + rec1.height;
    float bottom2 = rec2.y + rec2.height;
    float bottom = bottom1 < bottom2 ? bottom1 : bottom2;
    Rectangle result = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (left < right && top < bottom) {
        result.x = left;
        result.y = top;
        result.width = right - left;
        result.height = bottom - top;
    }
    return result;
}

GlyphInfo AdvanceGlyph(GlyphInfo glyph, int extra) {
    GlyphInfo result = {
        glyph.value + extra,
        glyph.advance + 1.5f,
        glyph.offset + (long long)extra * 100LL
    };
    return result;
}

TimerSample StepTimer(TimerSample sample, double delta) {
    TimerSample result = {
        sample.ticks + 1,
        sample.seconds + delta
    };
    return result;
}

FloatTag StepFloatTag(FloatTag item, long long bonus) {
    FloatTag result = {
        item.value + 2.25,
        item.tag + bonus
    };
    return result;
}

long long CheckSpillAbi(
    long long a, long long b, long long c, long long d, long long e,
    GlyphInfo glyph, long long tail_int,
    double f0, double f1, double f2, double f3, double f4, double f5, double f6,
    Rectangle rec, double tail_float
) {
    long long int_part = a + b * 2 + c * 3 + d * 4 + e * 5 +
                         (long long)glyph.value * 10 + (long long)glyph.advance * 100 +
                         glyph.offset + tail_int * 1000;
    long long float_part = (long long)(f0 + f1 + f2 + f3 + f4 + f5 + f6 +
                                       (double)rec.x + (double)rec.y + (double)rec.width + (double)rec.height +
                                       tail_float * 10.0);
    return int_part + float_part;
}

int CheckMockState(void) {
    return state_flags == 7 ? 0 : state_flags + 100;
}
