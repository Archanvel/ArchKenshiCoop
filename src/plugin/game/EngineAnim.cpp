// EngineAnim.cpp - reading (and, later, mirroring) a body's skeletal animation.
//
// Kenshi's own AnimationClass has no usable interface in KenshiLib, but the
// rendered body is an Ogre entity whose animation states are plain Ogre: name,
// time position, weight, enabled. That is everything a peer needs to show the
// same motion instead of running its own.
//
// Owner state: none. Main thread only; every engine touch is SEH-guarded.

#include "EngineInternal.h"
#include "Engine.h"

#include <kenshi/Appearance.h>
#include <ogre/OgreEntity.h>
#include <ogre/OgreAnimationState.h>

#include <cstdio>
#include <cstring>

namespace coop {
namespace engine {

unsigned int readAnimStates(Character* c, AnimStateRead* out, unsigned int maxOut) {
    if (!c || !out || maxOut == 0) return 0;
    unsigned int n = 0;
    __try {
        AppearanceBase* ap = c->getAppearance();
        if (!ap) return 0;
        Ogre::Entity* body = ap->getBody();
        if (!body) return 0;
        Ogre::AnimationStateSet* set = body->getAllAnimationStates();
        if (!set) return 0;
        Ogre::ConstEnabledAnimationStateIterator it = set->getEnabledAnimationStateIterator();
        while (it.hasMoreElements() && n < maxOut) {
            const Ogre::AnimationState* st = it.getNext();
            if (!st) continue;
            AnimStateRead& r = out[n];
            const Ogre::String& nm = st->getAnimationName();
            strncpy(r.name, nm.c_str(), sizeof(r.name) - 1);
            r.name[sizeof(r.name) - 1] = 0;
            r.time   = st->getTimePosition();
            r.length = st->getLength();
            r.weight = st->getWeight();
            r.loop   = st->getLoop() ? 1 : 0;
            ++n;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return n;
    }
    return n;
}

// Kenshi's Ogre keys animation states by an unsigned id, not by name, so the
// name-taking header methods do not exist in the game's OgreMain. The id-taking
// ones are reached by their exported names; the full set is walked through the
// std::map the set owns (MSVC 2010 x64 node: left, parent, right, key, value,
// colour, isnil).
typedef Ogre::AnimationState* (*EntGetAnimFn)(const Ogre::Entity*, unsigned int);
typedef bool (*EntHasAnimFn)(const Ogre::Entity*, unsigned int);
struct AnimMapIt { void* begin; void* cur; void* end; void* spare[2]; }; // Ogre IteratorWrapper: begin, current, end
typedef AnimMapIt* (*SetIterFn)(Ogre::AnimationStateSet*, AnimMapIt*);
static EntGetAnimFn g_entGetAnim = 0;
static EntHasAnimFn g_entHasAnim = 0;
static SetIterFn    g_setIter    = 0;
static void animResolve() {
    static bool done = false;
    if (done) return;
    done = true;
    HMODULE m = GetModuleHandleA("OgreMain_x64.dll");
    if (!m) return;
    g_entGetAnim = (EntGetAnimFn)GetProcAddress(m, "?getAnimationState@Entity@Ogre@@QEBAPEAVAnimationState@2@I@Z");
    g_entHasAnim = (EntHasAnimFn)GetProcAddress(m, "?hasAnimationState@Entity@Ogre@@QEBA_NI@Z");
    g_setIter    = (SetIterFn)GetProcAddress(m, "?getAnimationStateIterator@AnimationStateSet@Ogre@@QEAA?AV?$MapIterator@V?$map@IPEAVAnimationState@Ogre@@U?$less@I@std@@V?$STLAllocator@U?$pair@$$CBIPEAVAnimationState@Ogre@@@std@@V?$CategorisedAllocPolicy@$0A@@Ogre@@@2@@std@@@2@XZ");
}
struct AnimNode { AnimNode* left; AnimNode* parent; AnimNode* right; unsigned int key; unsigned int pad; Ogre::AnimationState* val; char color; char isnil; };
static AnimNode* animNext(AnimNode* n) {
    if (!n->right->isnil) { n = n->right; while (!n->left->isnil) n = n->left; return n; }
    AnimNode* p = n->parent;
    while (!p->isnil && n == p->right) { n = p; p = p->parent; }
    return p;
}

unsigned int listAnimNames(Character* c, char* out, unsigned int cap) {
    if (!c || !out || cap == 0) return 0;
    out[0] = 0;
    animResolve();
    if (!g_setIter) return 0;
    unsigned int n = 0, len = 0;
    __try {
        AppearanceBase* ap = c->getAppearance();
        Ogre::Entity* body = ap ? ap->getBody() : 0;
        Ogre::AnimationStateSet* set = body ? body->getAllAnimationStates() : 0;
        if (!set) return 0;
        AnimMapIt it; memset(&it, 0, sizeof(it));
        g_setIter(set, &it);
        AnimNode* cur = (AnimNode*)it.cur; AnimNode* end = (AnimNode*)it.end;
        for (unsigned int guard = 0; cur && cur != end && guard < 2000; ++guard) {
            Ogre::AnimationState* st = cur->val;
            if (st) {
                const Ogre::String& nm = st->getAnimationName();
                char e[96];
                int el = _snprintf(e, sizeof(e) - 1, "%s=%u|", nm.c_str(), cur->key);
                e[sizeof(e) - 1] = 0;
                if (el > 0 && len + (unsigned int)el + 1 < cap) { memcpy(out + len, e, el); len += el; out[len] = 0; }
                ++n;
            }
            cur = animNext(cur);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return n; }
    return n;
}

unsigned int readAnimIds(Character* c, AnimIdState* out, unsigned int maxOut) {
    if (!c || !out || maxOut == 0) return 0;
    animResolve();
    if (!g_setIter) return 0;
    unsigned int n = 0;
    __try {
        AppearanceBase* ap = c->getAppearance();
        Ogre::Entity* body = ap ? ap->getBody() : 0;
        Ogre::AnimationStateSet* set = body ? body->getAllAnimationStates() : 0;
        if (!set) return 0;
        AnimMapIt it; memset(&it, 0, sizeof(it));
        g_setIter(set, &it);
        AnimNode* cur = (AnimNode*)it.cur; AnimNode* end = (AnimNode*)it.end;
        for (unsigned int guard = 0; cur && cur != end && guard < 2000; ++guard) {
            Ogre::AnimationState* st = cur->val;
            if (st && st->getEnabled() && n < maxOut) {
                float w = st->getWeight();
                if (w > 0.02f) {
                    out[n].id = cur->key;
                    out[n].time = st->getTimePosition();
                    out[n].weight = w;
                    ++n;
                }
            }
            cur = animNext(cur);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return n; }
    return n;
}

int applyAnimSet(Character* c, const AnimIdState* in, unsigned int n, unsigned int* foreign) {
    if (foreign) *foreign = 0;
    if (!c || (!in && n != 0)) return -1;
    animResolve();
    if (!g_setIter) return -1;
    int set_ = 0;
    __try {
        AppearanceBase* ap = c->getAppearance();
        Ogre::Entity* body = ap ? ap->getBody() : 0;
        Ogre::AnimationStateSet* set = body ? body->getAllAnimationStates() : 0;
        if (!set) return -1;
        AnimMapIt it; memset(&it, 0, sizeof(it));
        g_setIter(set, &it);
        AnimNode* cur = (AnimNode*)it.cur; AnimNode* end = (AnimNode*)it.end;
        for (unsigned int guard = 0; cur && cur != end && guard < 2000; ++guard) {
            Ogre::AnimationState* st = cur->val;
            if (st) {
                const AnimIdState* want = 0;
                for (unsigned int i = 0; i < n; ++i) if (in[i].id == cur->key) { want = &in[i]; break; }
                if (want) {
                    float len = st->getLength();
                    float t = want->time;
                    if (len > 0.0001f) {
                        if (st->getLoop()) { while (t >= len) t -= len; }
                        else if (t > len) t = len;
                    }
                    if (!st->getEnabled()) st->setEnabled(true);
                    st->setWeight(want->weight);
                    st->setTimePosition(t);
                    ++set_;
                } else if (st->getEnabled()) {
                    st->setEnabled(false);
                    if (foreign) ++*foreign;
                }
            }
            cur = animNext(cur);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return set_; }
    return set_;
}

// Force the state with this id on. Returns -1 when the body has none, else its
// enabled flag as found (did the engine keep what we wrote last frame?).
int forceAnimState(Character* c, unsigned int id, float time, float weight, float* wasWeight) {
    if (!c) return -1;
    animResolve();
    if (!g_entGetAnim || !g_entHasAnim) return -1;
    __try {
        AppearanceBase* ap = c->getAppearance();
        Ogre::Entity* body = ap ? ap->getBody() : 0;
        if (!body || !g_entHasAnim(body, id)) return -1;
        Ogre::AnimationState* st = g_entGetAnim(body, id);
        if (!st) return -1;
        int was = st->getEnabled() ? 1 : 0;
        if (wasWeight) *wasWeight = st->getWeight();
        st->setEnabled(true);
        st->setWeight(weight);
        st->setTimePosition(time);
        return was;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

} // namespace engine
} // namespace coop
