#include <Geode/Geode.hpp>
#include <Geode/modify/GJDifficultySprite.hpp>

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

// Where the round face sits inside each frame (the tongue hangs below it).
// Face circle spans 848 of the GIF's 1200 px width, centered at y = 441.5 of 1072.
static constexpr float kFaceWidthFraction = 848.f / 1200.f;
static constexpr float kFaceCenterFromTop = 441.5f / 1072.f;

static constexpr int kNormalDifficulty = 2;
static constexpr int kAnimTag = 0x6E66;  // "nf"
static char const* kAnimCacheKey = "alexander.animated-normal-face/anim";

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

class $modify(AnimatedNormalFace, GJDifficultySprite) {
    void updateDifficultyFrame(int difficulty, GJDifficultyName name) {
        GJDifficultySprite::updateDifficultyFrame(difficulty, name);

        // The frame can change (e.g. when a level gets rated), so clear any old animation first.
        if (auto old = this->getChildByTag(kAnimTag)) old->removeFromParent();

        if (difficulty != kNormalDifficulty) return;
        if (!Mod::get()->getSettingValue<bool>("enabled")) return;
        // A sprite in a batch node can't hold children with a different texture.
        if (this->getBatchNode()) return;

        auto anim = getFaceAnimation();
        if (!anim) return;

        auto first = static_cast<CCAnimationFrame*>(anim->getFrames()->objectAtIndex(0));
        auto face = CCSprite::createWithSpriteFrame(first->getSpriteFrame());
        if (!face) return;

        // Keep the original sprite's size for layout but stop it drawing.
        auto size = this->getContentSize();
        this->setTextureRect(CCRectZero, false, size);

        // Line the round part of the GIF up with the original face.
        float const sizeMult = static_cast<float>(Mod::get()->getSettingValue<double>("size"));
        float const faceWidth = face->getContentSize().width * kFaceWidthFraction;
        face->setScale(size.width * sizeMult / faceWidth);
        face->setAnchorPoint({0.5f, 1.f - kFaceCenterFromTop});
        face->setPosition(size / 2);
        face->setTag(kAnimTag);
        face->setZOrder(1);
        this->addChild(face);

        face->runAction(CCRepeatForever::create(CCAnimate::create(anim)));
    }
};
