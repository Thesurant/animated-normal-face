#include <Geode/Geode.hpp>
#include <Geode/modify/CCSprite.hpp>
#include <Geode/modify/MenuLayer.hpp>

using namespace geode::prelude;

// Sprite sheet made from the GIF: 49 frames, 8 per row, each 256x229 px.
static constexpr int kFrameCount = 49;
static constexpr int kColumns = 8;
static constexpr float kFrameW = 256.f;
static constexpr float kFrameH = 229.f;

// How long each frame stays up, in 30 ms steps (copied from the GIF).
static constexpr int kDelayUnits[kFrameCount] = {
    1,1,1,3,1,1,1,2,1,1,1,1,1,1,2,1,1,1,1,1,1,1,1,1,1,1,8,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
};
static constexpr float kSecondsPerUnit = 0.03f;

// Measured on the original 1200x1072 GIF across every frame.
// The whole animation (face + tongue) covers x 176..1024, y 16..1051.
static constexpr float kGifW = 1200.f, kGifH = 1072.f;
static constexpr float kAllLeft = 176.f, kAllRight = 1024.f, kAllTop = 16.f, kAllBottom = 1051.f;
// The round face alone is 848 px wide, centered 441.5 px from the top.
static constexpr float kFaceTop = 18.f, kFaceBottom = 865.f;

static constexpr int kAnimTag = 0x6E66;  // "nf"
static char const* kAnimCacheKey = "alexander.animated-normal-face/anim";

// The Normal face has a short and a long version; both get the animation.
static char const* kNormalFrameNames[] = {
    "difficulty_02_btn_001.png",
    "difficulty_02_btn2_001.png",
};
static CCSpriteFrame* g_normalFrames[2] = {nullptr, nullptr};
static bool g_framesLooked = false;

// Grab the game's Normal face frames so any sprite showing one can be spotted
// by a pointer compare. Redone on every main menu load, since changing texture
// quality reloads every sprite frame.
static void refreshNormalFrames() {
    auto cache = CCSpriteFrameCache::sharedSpriteFrameCache();
    for (int i = 0; i < 2; i++) {
        CC_SAFE_RELEASE_NULL(g_normalFrames[i]);
        g_normalFrames[i] = cache->spriteFrameByName(kNormalFrameNames[i]);
        CC_SAFE_RETAIN(g_normalFrames[i]);
    }
    g_framesLooked = true;
}

static bool isNormalFrame(CCSpriteFrame* frame) {
    if (!frame) return false;
    if (!g_framesLooked) refreshNormalFrames();
    return frame == g_normalFrames[0] || frame == g_normalFrames[1];
}

static CCAnimation* getFaceAnimation() {
    auto cache = CCAnimationCache::sharedAnimationCache();
    if (auto anim = cache->animationByName(kAnimCacheKey)) return anim;

    auto tex = CCTextureCache::sharedTextureCache()->addImage("normal-face-sheet.png"_spr, false);
    if (!tex) {
        log::error("Couldn't load normal-face-sheet.png");
        return nullptr;
    }

    // CCSpriteFrame rects are in points, the sheet is laid out in pixels.
    float const scale = CC_CONTENT_SCALE_FACTOR();
    auto frames = CCArray::create();
    for (int i = 0; i < kFrameCount; i++) {
        CCRect rect(
            (i % kColumns) * kFrameW / scale,
            (i / kColumns) * kFrameH / scale,
            kFrameW / scale,
            kFrameH / scale
        );
        auto spriteFrame = CCSpriteFrame::createWithTexture(tex, rect);
        auto animFrame = new CCAnimationFrame();
        animFrame->initWithSpriteFrame(spriteFrame, static_cast<float>(kDelayUnits[i]), nullptr);
        animFrame->autorelease();
        frames->addObject(animFrame);
    }

    // One pass per CCAnimate; CCRepeatForever handles the looping.
    auto anim = CCAnimation::create(frames, kSecondsPerUnit, 1);
    cache->addAnimation(anim, kAnimCacheKey);
    return anim;
}

static void removeFace(CCSprite* sprite) {
    if (!sprite->getChildrenCount()) return;
    if (auto old = sprite->getChildByTag(kAnimTag)) old->removeFromParent();
}

static void attachFace(CCSprite* sprite) {
    // A sprite in a batch node can only draw children from its own texture.
    if (sprite->getBatchNode()) return;

    auto size = sprite->getContentSize();
    if (size.width <= 0.f || size.height <= 0.f) return;

    // Keep the original sprite's size for layout, but stop it drawing.
    sprite->setTextureRect(CCRectZero, false, size);

    if (sprite->getChildrenCount() && sprite->getChildByTag(kAnimTag)) return;

    auto anim = getFaceAnimation();
    if (!anim) return;

    auto first = static_cast<CCAnimationFrame*>(anim->getFrames()->objectAtIndex(0));
    auto face = CCSprite::createWithSpriteFrame(first->getSpriteFrame());
    if (!face) return;

    // Frame size in points; the GIF's pixel measurements scale with it.
    auto frameSize = face->getContentSize();
    float const pxToPt = frameSize.width / kGifW;
    float const sizeMult = static_cast<float>(Mod::get()->getSettingValue<double>("size"));

    float scale;
    CCPoint anchor;
    if (Mod::get()->getSettingValue<bool>("match-face-size")) {
        // Round face the same width as the original; the tongue hangs out below.
        float faceW = (kAllRight - kAllLeft) * pxToPt;
        scale = size.width / faceW;
        anchor = ccp(0.5f, 1.f - ((kFaceTop + kFaceBottom) / 2.f) / kGifH);
    }
    else {
        // Shrink the whole animation, tongue included, to fit the original's box.
        float allW = (kAllRight - kAllLeft) * pxToPt;
        float allH = (kAllBottom - kAllTop) * pxToPt;
        scale = std::min(size.width / allW, size.height / allH);
        anchor = ccp(
            ((kAllLeft + kAllRight) / 2.f) / kGifW,
            1.f - ((kAllTop + kAllBottom) / 2.f) / kGifH
        );
    }

    face->setScale(scale * sizeMult);
    face->setAnchorPoint(anchor);
    face->setPosition(size / 2);
    face->setTag(kAnimTag);
    face->setZOrder(1);
    sprite->addChild(face);

    face->runAction(CCRepeatForever::create(CCAnimate::create(anim)));
}

// Every way a sprite can show the Normal face (create, init, a later frame swap)
// ends in setDisplayFrame, so one hook covers every menu: level lists, level
// pages, map packs, search filters, the main levels, gauntlets, and so on.
class $modify(AnimatedNormalSprite, CCSprite) {
    void setDisplayFrame(CCSpriteFrame* frame) {
        CCSprite::setDisplayFrame(frame);

        if (isNormalFrame(frame)) {
            if (Mod::get()->getSettingValue<bool>("enabled")) attachFace(this);
        }
        else {
            removeFace(this);
        }
    }
};

class $modify(AnimatedNormalMenu, MenuLayer) {
    bool init() {
        refreshNormalFrames();
        return MenuLayer::init();
    }
};
