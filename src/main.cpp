#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

using namespace geode::prelude;

// How this works
// ---------------
// GD draws the Normal face from one small region of a sprite sheet texture.
// Instead of covering the face with a new sprite (which broke graying, labels
// and the level lists), this mod redraws that region of the texture with the
// next frame of the animation. Every place that shows the Normal face then
// animates on its own, keeps the game's own coloring and labels, and stays
// exactly the original face's size.

// Sprite sheet made from the GIF: 49 frames, 8 per row, each 256x229 px.
static constexpr int kFrameCount = 49;
static constexpr int kColumns = 8;
static constexpr int kFrameW = 256;
static constexpr int kFrameH = 229;

// How long each frame stays up, in 30 ms steps (copied from the GIF).
static constexpr int kDelayUnits[kFrameCount] = {
    1,1,1,3,1,1,1,2,1,1,1,1,1,1,2,1,1,1,1,1,1,1,1,1,1,1,8,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
};
static constexpr float kSecondsPerUnit = 0.03f;

// Measured on the original 1200x1072 GIF across every frame: the whole
// animation (face + tongue) covers x 176..1024, y 16..1051.
static constexpr float kGifW = 1200.f, kGifH = 1072.f;
static constexpr float kAllLeft = 176.f, kAllRight = 1024.f, kAllTop = 16.f, kAllBottom = 1051.f;

// The Normal face has a short and a long version; both get the animation.
static char const* kNormalFrameNames[] = {
    "difficulty_02_btn_001.png",
    "difficulty_02_btn2_001.png",
};

using Pixels = std::vector<uint8_t>;  // RGBA8888, premultiplied alpha

// One region of a game texture that shows the Normal face.
struct Target {
    CCTexture2D* texture = nullptr;  // retained
    int x = 0, y = 0;                // top-left of the region in the texture, pixels
    int w = 0, h = 0;                // region size as stored in the texture
    std::vector<Pixels> frames;      // every animation frame, ready to upload
};

// The GIF frames, loaded once from the mod's sprite sheet.
static Pixels g_sheet;
static int g_sheetW = 0, g_sheetH = 0;

static bool loadSheet() {
    if (!g_sheet.empty()) return true;

    auto image = new CCImage();
    bool ok = image->initWithImageFile("normal-face-sheet.png"_spr);
    if (!ok || !image->getData() || !image->hasAlpha()) {
        log::error("Couldn't load normal-face-sheet.png");
        image->release();
        return false;
    }

    g_sheetW = image->getWidth();
    g_sheetH = image->getHeight();
    g_sheet.assign(image->getData(), image->getData() + size_t(g_sheetW) * g_sheetH * 4);

    // GD's textures use premultiplied alpha, so ours has to match.
    if (!image->isPremultipliedAlpha()) {
        for (size_t i = 0; i < g_sheet.size(); i += 4) {
            uint8_t a = g_sheet[i + 3];
            for (int c = 0; c < 3; c++) g_sheet[i + c] = uint8_t((g_sheet[i + c] * a + 127) / 255);
        }
    }
    image->release();
    return true;
}

// Bilinear read from one frame of the sheet. Outside the frame is transparent.
static void sampleFrame(int frame, float sx, float sy, float out[4]) {
    int const fx = (frame % kColumns) * kFrameW;
    int const fy = (frame / kColumns) * kFrameH;
    sx -= 0.5f;
    sy -= 0.5f;
    int const x0 = int(std::floor(sx)), y0 = int(std::floor(sy));
    float const tx = sx - x0, ty = sy - y0;
    out[0] = out[1] = out[2] = out[3] = 0.f;
    for (int j = 0; j < 2; j++) {
        for (int i = 0; i < 2; i++) {
            int px = x0 + i, py = y0 + j;
            if (px < 0 || py < 0 || px >= kFrameW || py >= kFrameH) continue;
            float wgt = (i ? tx : 1.f - tx) * (j ? ty : 1.f - ty);
            uint8_t const* p = &g_sheet[(size_t(fy + py) * g_sheetW + (fx + px)) * 4];
            for (int c = 0; c < 4; c++) out[c] += p[c] * wgt;
        }
    }
}

// Draws one animation frame, scaled to fit a w x h box (as the sprite shows it,
// not as the texture stores it), then turns it to match how the region sits in
// the texture.
static Pixels renderFrame(int frame, int w, int h, bool rotated) {
    // The part of a 256x229 frame that the animation actually uses.
    float const cropX = kAllLeft / kGifW * kFrameW;
    float const cropY = kAllTop / kGifH * kFrameH;
    float const cropW = (kAllRight - kAllLeft) / kGifW * kFrameW;
    float const cropH = (kAllBottom - kAllTop) / kGifH * kFrameH;

    // Fit the whole animation, tongue included, inside the box, centered.
    float const scale = std::min(w / cropW, h / cropH);
    float const offX = (w - cropW * scale) / 2.f;
    float const offY = (h - cropH * scale) / 2.f;

    constexpr int kSub = 4;  // 4x4 samples per pixel keeps the downscale smooth
    Pixels upright(size_t(w) * h * 4);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float acc[4] = {0, 0, 0, 0};
            for (int sj = 0; sj < kSub; sj++) {
                for (int si = 0; si < kSub; si++) {
                    float dx = x + (si + 0.5f) / kSub - offX;
                    float dy = y + (sj + 0.5f) / kSub - offY;
                    float s[4];
                    sampleFrame(frame, cropX + dx / scale, cropY + dy / scale, s);
                    for (int c = 0; c < 4; c++) acc[c] += s[c];
                }
            }
            uint8_t* o = &upright[(size_t(y) * w + x) * 4];
            for (int c = 0; c < 4; c++) {
                o[c] = uint8_t(std::clamp(acc[c] / (kSub * kSub) + 0.5f, 0.f, 255.f));
            }
        }
    }

    if (!rotated) return upright;

    // Rotated sheet regions store the image turned 90 degrees clockwise:
    // the region is h wide and w tall, and texture pixel (ax, ay) holds image
    // pixel (x = ay, y = h - 1 - ax).
    Pixels turned(upright.size());
    for (int ay = 0; ay < w; ay++) {
        for (int ax = 0; ax < h; ax++) {
            int ix = ay, iy = h - 1 - ax;
            std::copy_n(&upright[(size_t(iy) * w + ix) * 4], 4, &turned[(size_t(ay) * h + ax) * 4]);
        }
    }
    return turned;
}

class FaceAnimator : public CCNode {
public:
    static FaceAnimator* get() {
        static FaceAnimator* instance = [] {
            auto node = new FaceAnimator();
            node->init();
            // Never released: it lives as long as the game does.
            CCDirector::sharedDirector()->getScheduler()->scheduleUpdateForTarget(node, 0, false);
            return node;
        }();
        return instance;
    }

    // Find the Normal face in the game's textures and prepare every frame for it.
    // Called on each main menu load, because changing texture quality reloads
    // the sprite sheets.
    void setUp() {
        if (!Mod::get()->getSettingValue<bool>("enabled")) return;
        // Coming back to the main menu without a texture reload: nothing to redo.
        if (!m_targets.empty() && this->targetsStillValid()) return;
        this->clearTargets();
        if (!loadSheet()) return;

        auto cache = CCSpriteFrameCache::sharedSpriteFrameCache();
        for (auto name : kNormalFrameNames) {
            auto frame = cache->spriteFrameByName(name);
            if (!frame) continue;
            auto tex = frame->getTexture();
            if (!tex) continue;
            if (tex->getPixelFormat() != kCCTexture2DPixelFormat_RGBA8888) {
                log::warn("{} isn't in an RGBA8888 texture, so it can't be animated", name);
                continue;
            }

            auto rect = frame->getRectInPixels();
            bool const rotated = frame->isRotated();
            int const w = int(std::lround(rect.size.width));
            int const h = int(std::lround(rect.size.height));
            int const x = int(std::lround(rect.origin.x));
            int const y = int(std::lround(rect.origin.y));
            if (w <= 0 || h <= 0) continue;

            // The short and long names can point at the same picture.
            bool duplicate = false;
            for (auto& t : m_targets) {
                if (t.texture == tex && t.x == x && t.y == y) duplicate = true;
            }
            if (duplicate) continue;

            Target t;
            t.texture = tex;
            tex->retain();
            t.x = x;
            t.y = y;
            t.w = rotated ? h : w;
            t.h = rotated ? w : h;
            t.frames.reserve(kFrameCount);
            for (int i = 0; i < kFrameCount; i++) {
                t.frames.push_back(renderFrame(i, w, h, rotated));
            }
            m_targets.push_back(std::move(t));
        }

        m_frame = 0;
        m_elapsed = 0.f;
        this->upload();
    }

    void update(float dt) override {
        if (m_targets.empty()) return;
        m_elapsed += dt;
        bool changed = false;
        // Catch up if a slow frame skipped past several animation frames.
        while (m_elapsed >= kDelayUnits[m_frame] * kSecondsPerUnit) {
            m_elapsed -= kDelayUnits[m_frame] * kSecondsPerUnit;
            m_frame = (m_frame + 1) % kFrameCount;
            changed = true;
        }
        if (changed) this->upload();
    }

private:
    std::vector<Target> m_targets;
    int m_frame = 0;
    float m_elapsed = 0.f;

    // True if the game still draws the Normal face from the same textures and spots.
    bool targetsStillValid() {
        auto cache = CCSpriteFrameCache::sharedSpriteFrameCache();
        for (auto name : kNormalFrameNames) {
            auto frame = cache->spriteFrameByName(name);
            if (!frame) continue;
            bool found = false;
            for (auto& t : m_targets) {
                if (t.texture == frame->getTexture()
                    && t.x == int(std::lround(frame->getRectInPixels().origin.x))
                    && t.y == int(std::lround(frame->getRectInPixels().origin.y))) {
                    found = true;
                }
            }
            if (!found) return false;
        }
        return true;
    }

    void clearTargets() {
        for (auto& t : m_targets) t.texture->release();
        m_targets.clear();
    }

    void upload() {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        for (auto& t : m_targets) {
            ccGLBindTexture2D(t.texture->getName());
            glTexSubImage2D(
                GL_TEXTURE_2D, 0, t.x, t.y, t.w, t.h,
                GL_RGBA, GL_UNSIGNED_BYTE, t.frames[m_frame].data()
            );
        }
    }
};

class $modify(AnimatedNormalMenu, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        FaceAnimator::get()->setUp();
        return true;
    }
};
