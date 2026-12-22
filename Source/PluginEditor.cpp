#include "PluginEditor.h"
#include "BinaryData.h"

namespace lay
{
// main page (design units, 1440 x 900)
constexpr float PX = 924, PY = 34, PW = 486;
constexpr float CXP = PX + PW / 2;
constexpr float SEL_Y = 196, SEL_H = 124;
constexpr float KNY = 394, KNW = PX + 22 + 110, KNC = PX + PW - 22 - 110, KR = 36;
constexpr float CAST_Y = 498;
constexpr float SLOT_Y = 586, SLOT_W = 140, SLOT_H = 180;
inline float slotX(int k) { return PX + 22 + (float) k * (SLOT_W + 11); }
constexpr float BTN_Y = SLOT_Y + 132, BTN_R = 13;
constexpr float OFFS[4] = { -45, -15, 15, 45 };
constexpr float BOT_Y = 786;
constexpr float MED_X = 468, MED_Y = 452, MED_S = 836.0f / 1800.0f;
// combo page
constexpr float HX = 50, HW = 214, TX0 = 280, TX1 = 1388, LY0 = 162, LH = 142, LG = 10, SEC = 7.0f;
inline float laneY(int i) { return LY0 + (float) i * (LH + LG); }
inline float tx(double t) { return TX0 + (TX1 - TX0) * (float) (t / SEC); }
}

static const char* kSchoolTitle[8] = { "PYROMANCY", "STORMCALLING", "ARCANA", "DIVINITY", "CRYOMANCY", "GEOMANCY", "NECROMANCY", "DRUIDRY" };
static const char* kSchoolKey[8] = { "FIRE", "LIGHTNING", "ARCANE", "HOLY", "ICE", "EARTH", "DARK", "NATURE" };

juce::Colour SpellEditor::accOf(int s)
{
    static const float c[8][3] = { { 1.0f, 0.42f, 0.12f }, { 0.62f, 0.48f, 1.0f }, { 1.0f, 0.36f, 0.88f }, { 1.0f, 0.82f, 0.40f },
                                   { 0.45f, 0.90f, 1.0f }, { 0.95f, 0.60f, 0.25f }, { 0.30f, 1.0f, 0.62f }, { 0.62f, 0.95f, 0.28f } };
    const int k = juce::jlimit(0, 7, s);
    return juce::Colour::fromFloatRGBA(c[k][0], c[k][1], c[k][2], 1.0f);
}
juce::Colour SpellEditor::acc() const { return accOf(proc.getSchool()); }

SpellEditor::SpellEditor(SpellProcessor& p) : AudioProcessorEditor(&p), proc(p)
{
    typeface = juce::Typeface::createSystemTypefaceFor(BinaryData::CinzelBold_ttf, (size_t) BinaryData::CinzelBold_ttfSize);
    comboFull = juce::ImageFileFormat::loadFrom(BinaryData::static_COMBO_jpg, (size_t) BinaryData::static_COMBO_jpgSize);
    setResizable(true, true);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio(1440.0 / 900.0);
    setResizeLimits(800, 500, 1440, 900);
    setSize(1152, 720);
    loadBackground();
    startTimerHz(30);
}

SpellEditor::~SpellEditor() { stopTimer(); }

void SpellEditor::loadBackground()
{
    const int s = proc.getSchool();
    if (s == bgSchool && bgFull.isValid()) return;
    bgSchool = s;
    int size = 0;
    const juce::String name = juce::String("static_") + kSchoolKey[s] + "_jpg";
    if (const char* data = BinaryData::getNamedResource(name.toRawUTF8(), size))
        bgFull = juce::ImageFileFormat::loadFrom(data, (size_t) size);
    rebuildScaled();
}

void SpellEditor::rebuildScaled()
{
    if (getWidth() <= 0) return;
    const float ds = juce::jlimit(1.0f, 3.0f, physScale);
    const int w = juce::jlimit(200, 2880, juce::roundToInt((float) getWidth() * ds));
    const int h = juce::roundToInt((float) w * 900.0f / 1440.0f);
    if (bgFull.isValid()) bgScaled = bgFull.rescaled(w, h, juce::Graphics::highResamplingQuality);
    if (comboFull.isValid()) comboScaled = comboFull.rescaled(w, h, juce::Graphics::highResamplingQuality);
}

void SpellEditor::resized()
{
    sc = (float) getWidth() / 1440.0f;
    rebuildScaled();
}

juce::Font SpellEditor::cinzel(float h, float kern) const
{
    juce::Font f(juce::FontOptions().withTypeface(typeface).withHeight(h));
    return kern != 0.0f ? f.withExtraKerningFactor(kern) : f;
}

// text with a soft coloured glow (the "lit rune" look); size is close to the em size used for the rendered skin
void SpellEditor::glowText(juce::Graphics& g, const juce::String& s, float cx, float baseline, float size, juce::Colour c, float glow, float kern, bool left)
{
    juce::GlyphArrangement ga;
    ga.addLineOfText(cinzel(size * 1.28f, kern), s, 0.0f, 0.0f);
    juce::Path p; ga.createPath(p);
    const auto b = p.getBounds();
    const float w = ga.getBoundingBox(0, -1, true).getWidth();
    p.applyTransform(juce::AffineTransform::translation(left ? cx : cx - w * 0.5f, baseline));
    juce::ignoreUnused(b);
    if (glow > 0.0f)
    {
        const float k = sc;
        juce::DropShadow(c.withAlpha(0.55f), juce::jmax(1, juce::roundToInt(glow * 3.0f * k)), {}).drawForPath(g, p);
        juce::DropShadow(c.withAlpha(0.85f), juce::jmax(1, juce::roundToInt(glow * 1.0f * k)), {}).drawForPath(g, p);
    }
    g.setColour(c.interpolatedWith(juce::Colours::white, 0.35f));
    g.fillPath(p);
}

void SpellEditor::glowPath(juce::Graphics& g, const juce::Path& p, juce::Colour c, float glow, bool fill, float stroke)
{
    juce::Path q = p;
    if (!fill) { juce::Path s; juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath(s, p); q = s; }
    if (glow > 0.0f)
    {
        juce::DropShadow(c.withAlpha(0.5f), juce::jmax(1, juce::roundToInt(glow * 3.0f * sc)), {}).drawForPath(g, q);
        juce::DropShadow(c.withAlpha(0.8f), juce::jmax(1, juce::roundToInt(glow * sc)), {}).drawForPath(g, q);
    }
    g.setColour(c.interpolatedWith(juce::Colours::white, 0.3f));
    g.fillPath(q);
}

// the six form icons, the same drawings as on the rendered skin
juce::Path SpellEditor::formIcon(int form, float x, float y, float s, bool& filledParts, juce::Path& filled) const
{
    juce::Path p; filled.clear(); filledParts = false;
    auto P = [&](float dx, float dy) { return juce::Point<float>(x + dx * s, y + dy * s); };
    switch (form)
    {
        case sb::PROJECTILE:
            filled.addEllipse(P(12, 0).x - 9 * s, P(12, 0).y - 9 * s, 18 * s, 18 * s); filledParts = true;
            for (auto dl : { std::pair<float, float> { -7.0f, 16.0f }, { 0.0f, 24.0f }, { 7.0f, 16.0f } })
            { p.startNewSubPath(P(-2, dl.first)); p.lineTo(P(-2 - dl.second, dl.first)); }
            break;
        case sb::INSTANT:
            p.startNewSubPath(P(2, -20)); p.lineTo(P(-5, -3)); p.lineTo(P(3, -3)); p.lineTo(P(-3, 12));
            p.startNewSubPath(P(-22, 16)); p.lineTo(P(22, 16));
            for (float a : { -150.0f, -120.0f, -60.0f, -30.0f })
            {
                const float r = juce::degreesToRadians(a);
                p.startNewSubPath(P(-3 + 8 * std::cos(r), 14 + 8 * std::sin(r))); p.lineTo(P(-3 + 14 * std::cos(r), 14 + 14 * std::sin(r)));
            }
            break;
        case sb::NOVA:
            filled.addEllipse(x - 4 * s, y - 4 * s, 8 * s, 8 * s); filledParts = true;
            p.addEllipse(x - 10 * s, y - 10 * s, 20 * s, 20 * s);
            p.addEllipse(x - 17 * s, y - 17 * s, 34 * s, 34 * s);
            for (int k = 0; k < 16; ++k)
            {
                const float a0 = juce::MathConstants<float>::twoPi * (float) k / 16.0f, a1 = a0 + 0.2f;
                p.startNewSubPath(x + 23 * s * std::cos(a0), y + 23 * s * std::sin(a0));
                p.lineTo(x + 23 * s * std::cos(a1), y + 23 * s * std::sin(a1));
            }
            break;
        case sb::BEAM:
            filled.addEllipse(P(-20, 0).x - 5 * s, P(-20, 0).y - 5 * s, 10 * s, 10 * s); filledParts = true;
            filled.addRectangle(P(-14, -2).x, P(-14, -2).y, 38 * s, 4 * s);
            for (int sg : { -1, 1 })
            {
                p.startNewSubPath(P(-14, 0));
                for (int t = 1; t < 20; ++t) p.lineTo(P(-14 + (float) t * 2, (float) sg * (3.0f + 2.5f * std::sin((float) t * 1.3f))));
            }
            break;
        case sb::AURA:
            p.startNewSubPath(P(0, -20)); p.cubicTo(P(12, -14), P(17, -14), P(17, -14)); p.lineTo(P(17, 0));
            p.cubicTo(P(17, 10), P(8, 17), P(0, 21)); p.cubicTo(P(-8, 17), P(-17, 10), P(-17, 0));
            p.lineTo(P(-17, -14)); p.cubicTo(P(-17, -14), P(-12, -14), P(0, -20)); p.closeSubPath();
            p.startNewSubPath(P(-7, 3)); p.lineTo(P(0, -5)); p.lineTo(P(7, 3));
            p.startNewSubPath(P(-7, 10)); p.lineTo(P(0, 2)); p.lineTo(P(7, 10));
            break;
        default: // summon
        {
            p.addEllipse(P(-22, 10 - 8.4f).x, P(-22, 10 - 8.4f).y, 44 * s, 16.8f * s);
            juce::Point<float> pts[5];
            for (int k = 0; k < 5; ++k)
            {
                const float a = juce::degreesToRadians(-90.0f + 144.0f * (float) k);
                pts[k] = P(16 * std::cos(a), -6 + 12 * std::sin(a));
            }
            p.startNewSubPath(pts[0]); for (int k = 1; k < 5; ++k) p.lineTo(pts[k]); p.closeSubPath();
            break;
        }
    }
    return p;
}

// ------------------------------------------------------------------ waveforms (computed once per sound)
void SpellEditor::computeWave(Wave& w, const std::shared_ptr<const sb::SpellSound>& s, int width)
{
    w.src = s.get();
    w.lo.assign((size_t) width, 0.0f); w.hi.assign((size_t) width, 0.0f); w.secs = 0.0;
    if (!s || s->L.empty()) return;
    const size_t n = s->L.size();
    w.secs = s->seconds();
    float pk = 1.0e-6f;
    for (int x = 0; x < width; ++x)
    {
        const size_t a = n * (size_t) x / (size_t) width, b = std::max(a + 1, n * (size_t) (x + 1) / (size_t) width);
        float lo = 0.0f, hi = 0.0f;
        for (size_t i = a; i < b && i < n; ++i) { const float v = 0.5f * (s->L[i] + s->R[i]); lo = std::min(lo, v); hi = std::max(hi, v); }
        w.lo[(size_t) x] = lo; w.hi[(size_t) x] = hi; pk = std::max(pk, std::max(-lo, hi));
    }
    for (int x = 0; x < width; ++x) { w.lo[(size_t) x] /= pk; w.hi[(size_t) x] /= pk; }
}

void SpellEditor::refreshWaves()
{
    for (int k = 0; k < 3; ++k)
    {
        const auto sv = proc.getSlot(k);
        if (sv.snd.get() != waves[(size_t) k].src) computeWave(waves[(size_t) k], sv.snd, 208);
    }
    for (int i = 0; i < SpellProcessor::kLanes; ++i)
    {
        const auto ln = proc.getLane(i);
        if (ln.snd.get() != laneWaves[(size_t) i].src) computeWave(laneWaves[(size_t) i], ln.used ? ln.snd : nullptr, 600);
    }
}

void SpellEditor::timerCallback()
{
    bool full = false;
    if (proc.getVersion() != lastVersion) { lastVersion = proc.getVersion(); refreshWaves(); full = true; }
    if (bgSchool != proc.getSchool()) { loadBackground(); full = true; }
    const bool busy = proc.anyBusy();
    if (busy) busyPhase += 0.12f;
    const int pl = proc.playingWhat();
    if (pl != lastPlaying) { lastPlaying = pl; full = true; }
    if (status.isNotEmpty() && juce::Time::getMillisecondCounter() - statusTime > 5000) { status.clear(); full = true; }
    if (full) { repaint(); return; }
    // only the moving parts
    auto area = [&](float x, float y, float w, float h) { repaint(juce::Rectangle<float>(x, y, w, h).transformedBy(juce::AffineTransform::scale(sc)).getSmallestIntegerContainer().expanded(4)); };
    if (pl >= 0 && pl < 3 && page == Page::Main) area(lay::slotX(pl), lay::SLOT_Y, lay::SLOT_W, 110);
    if (pl == 10 && page == Page::Combo) { area(lay::TX0 - 10, lay::LY0 - 40, lay::TX1 - lay::TX0 + 20, 4 * (lay::LH + lay::LG) + 40); area(410, 796, 220, 62); }
    if (busy && page == Page::Main) area(lay::PX, lay::SLOT_Y, lay::PW, 120);
}

void SpellEditor::say(const juce::String& msg) { status = msg; statusTime = juce::Time::getMillisecondCounter(); repaint(); }

// ------------------------------------------------------------------ painting
void SpellEditor::paint(juce::Graphics& g)
{
    // keep the skin as sharp as the screen (Retina = 2 pixels per point)
    const float phys = juce::jlimit(1.0f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (std::abs(phys - physScale) > 0.01f) { physScale = phys; rebuildScaled(); }
    g.fillAll(juce::Colour(12, 12, 14));
    const auto& img = page == Page::Main ? bgScaled : comboScaled;
    if (img.isValid()) g.drawImage(img, getLocalBounds().toFloat());
    g.addTransform(juce::AffineTransform::scale(sc));
    if (page == Page::Main) drawMain(g); else drawCombo(g);
}

void SpellEditor::drawStudGlow(juce::Graphics& g, float cx, float cy, float r, juce::Colour c, float a)
{
    juce::Path p; p.addEllipse(cx - r, cy - r, r * 2, r * 2);
    juce::DropShadow(c.withAlpha(0.6f * a), juce::jmax(1, juce::roundToInt(6.0f * sc)), {}).drawForPath(g, p);
    g.setColour(c.withAlpha(0.9f * a)); g.strokePath(p, juce::PathStrokeType(1.6f));
}

void SpellEditor::drawKnobValue(juce::Graphics& g, float cx, float cy, float r0, float v, juce::Colour c)
{
    const float a0 = juce::degreesToRadians(150.0f), a = juce::degreesToRadians(150.0f + 240.0f * v);
    juce::Path arc; arc.addCentredArc(cx, cy, r0 + 6, r0 + 6, 0.0f, a0 + juce::MathConstants<float>::halfPi, a + juce::MathConstants<float>::halfPi, true);
    glowPath(g, arc, c, 3.0f, false, 2.6f);
    juce::Path ptr; ptr.startNewSubPath(cx + r0 * 0.3f * std::cos(a), cy + r0 * 0.3f * std::sin(a)); ptr.lineTo(cx + r0 * 0.66f * std::cos(a), cy + r0 * 0.66f * std::sin(a));
    glowPath(g, ptr, c, 3.0f, false, 3.4f);
}

void SpellEditor::drawWave(juce::Graphics& g, const Wave& w, juce::Rectangle<float> r, juce::Colour c, double playPos, float x0Clip, float x1Clip)
{
    if (w.lo.empty() || w.src == nullptr) return;
    const int n = (int) w.lo.size();
    juce::Path p;
    const float mid = r.getCentreY(), hh = r.getHeight() * 0.46f;
    for (int i = 0; i < n; ++i) { const float x = r.getX() + r.getWidth() * (float) i / (float) (n - 1); const float y = mid - std::max(0.02f, w.hi[(size_t) i]) * hh; if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y); }
    for (int i = n - 1; i >= 0; --i) { const float x = r.getX() + r.getWidth() * (float) i / (float) (n - 1); p.lineTo(x, mid - std::min(-0.02f, w.lo[(size_t) i]) * hh); }
    p.closeSubPath();
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(juce::Rectangle<float>(std::max(r.getX(), x0Clip), r.getY() - 4, std::min(r.getRight(), x1Clip) - std::max(r.getX(), x0Clip), r.getHeight() + 8).getSmallestIntegerContainer());
    juce::DropShadow(c.withAlpha(0.45f), juce::jmax(1, juce::roundToInt(5.0f * sc)), {}).drawForPath(g, p);
    g.setColour(c.withAlpha(0.95f)); g.fillPath(p);
    if (playPos >= 0.0)
    {
        const float x = r.getX() + r.getWidth() * (float) playPos;
        g.setColour(juce::Colours::white.withAlpha(0.9f)); g.drawLine(x, r.getY() + 2, x, r.getBottom() - 2, 1.4f);
    }
}

void SpellEditor::drawMain(juce::Graphics& g)
{
    using namespace lay;
    const auto c = acc();
    const int school = proc.getSchool(), form = proc.getSpell();
    // hovered sector of the seal
    if (hover >= H_SECTOR && hover < H_SECTOR + 8 && hover - H_SECTOR != school)
    {
        const int i = hover - H_SECTOR;
        const float a0 = juce::degreesToRadians(-112.5f + 45.0f * (float) i - 22.5f) + juce::MathConstants<float>::halfPi;
        juce::Path seg; seg.addPieSegment(MED_X - 362, MED_Y - 362, 724, 724, a0, a0 + juce::degreesToRadians(45.0f), 270.0f / 362.0f);
        g.setColour(accOf(i).withAlpha(0.13f)); g.fillPath(seg);
        g.setColour(accOf(i).withAlpha(0.45f)); g.strokePath(seg, juce::PathStrokeType(1.2f));
    }
    // spell: icon + name + form
    {
        bool hasFill = false; juce::Path fill;
        const juce::Path ic = formIcon(form, CXP, SEL_Y + 36, 1.05f, hasFill, fill);
        glowPath(g, ic, c, 3.0f, false, 2.4f);
        if (hasFill) glowPath(g, fill, c, 3.0f, true);
        const juce::String nm = juce::String(sb::SpellRenderer::spellName(school, form)).toUpperCase();
        glowText(g, nm, CXP, SEL_Y + 88, nm.length() < 13 ? 28.0f : 24.0f, c, 4.0f, 0.09f);
        g.setColour(juce::Colour::fromFloatRGBA(0.82f, 0.80f, 0.76f, 1.0f));
        g.setFont(cinzel(10.5f * 1.28f, 0.2f));
        g.drawText(juce::String(sb::SpellRenderer::formName(form)).toUpperCase() + "   " + juce::String(form + 1) + " / 6",
                   juce::Rectangle<float>(CXP - 150, SEL_Y + 97, 300, 18), juce::Justification::centred, false);
        for (int k = 0; k < 2; ++k) if (hover == H_PREV + k) drawStudGlow(g, k == 0 ? PX + 58 : PX + PW - 58, SEL_Y + SEL_H / 2, 24, c, 1.0f);
    }
    // knobs
    drawKnobValue(g, KNW, KNY, KR, proc.getWeight(), c);
    drawKnobValue(g, KNC, KNY, KR, proc.getCharacter(), c);
    if (hover == H_KNOB_W || pressed == H_KNOB_W) drawStudGlow(g, KNW, KNY, KR + 2, c, 0.5f);
    if (hover == H_KNOB_C || pressed == H_KNOB_C) drawStudGlow(g, KNC, KNY, KR + 2, c, 0.5f);
    // CAST hover
    if (hover == H_CAST)
    {
        juce::Path r; r.addRoundedRectangle(PX + 31, CAST_Y + 9, PW - 62, 52, 5);
        g.setColour(c.withAlpha(pressed == H_CAST ? 0.18f : 0.08f)); g.fillPath(r);
        glowPath(g, r, c, 3.0f, false, 1.6f);
    }
    // slots
    const int playing = proc.playingWhat();
    for (int k = 0; k < 3; ++k)
    {
        const float sx = slotX(k);
        const auto sv = proc.getSlot(k);
        const juce::Rectangle<float> wr(sx + 20, SLOT_Y + 42, SLOT_W - 40, 58);
        if (sv.busy && !waves[(size_t) k].src)
        {
            const float a = 0.45f + 0.35f * std::sin(busyPhase + (float) k);
            glowText(g, "CASTING", sx + SLOT_W / 2, SLOT_Y + 76, 10.0f, c.withAlpha(a), 2.0f, 0.2f);
        }
        else
        {
            drawWave(g, waves[(size_t) k], wr, sv.busy ? c.withAlpha(0.35f) : c, playing == k ? proc.playPosition() : -1.0);
            if (sv.busy) glowText(g, "CASTING", sx + SLOT_W / 2, SLOT_Y + 76, 10.0f, juce::Colours::white.withAlpha(0.55f + 0.3f * std::sin(busyPhase)), 2.0f, 0.2f);
        }
        if (waves[(size_t) k].secs > 0.0)
        {
            g.setColour(juce::Colour::fromFloatRGBA(0.62f, 0.61f, 0.58f, 1.0f));
            g.setFont(cinzel(8.0f * 1.28f, 0.1f));
            g.drawText(juce::String(waves[(size_t) k].secs, 2) + " s", juce::Rectangle<float>(sx, SLOT_Y + 104, SLOT_W, 13), juce::Justification::centred, false);
        }
        if (playing == k)
        {
            juce::Path r; r.addRoundedRectangle(sx + 9, SLOT_Y + 9, SLOT_W - 18, SLOT_H - 18, 5);
            glowPath(g, r, c, 4.0f, false, 1.4f);
            juce::Path tri; const float bx = sx + SLOT_W / 2 + OFFS[0], by = BTN_Y;
            tri.addTriangle(bx - 4, by - 7, bx + 7, by, bx - 4, by + 7);
            glowPath(g, tri, c, 3.0f, true);
        }
        for (int j = 0; j < 4; ++j)
        {
            const int code = (j == 0 ? H_SLOT_PLAY : j == 1 ? H_SLOT_NEW : j == 2 ? H_SLOT_DRAG : H_SLOT_ADD) + k;
            if (hover == code) drawStudGlow(g, sx + SLOT_W / 2 + OFFS[j], BTN_Y, BTN_R + 1, c, pressed == code ? 1.0f : 0.75f);
        }
        if (hover == H_SLOT_WAVE + k) { g.setColour(c.withAlpha(0.06f)); g.fillRoundedRectangle(wr.expanded(4), 4); }
    }
    // bottom: combo counter, button hovers
    {
        const int used = proc.lanesUsed();
        glowText(g, juce::String(used) + " / 4", PX + 22 + 176, BOT_Y + 33, 12.0f, used > 0 ? c : juce::Colour(150, 148, 142), used > 0 ? 2.5f : 0.0f, 0.1f);
        for (auto b : { std::pair<int, float> { H_COMBO_BTN, PX + 22 }, { H_ADV_BTN, PX + 248 } })
            if (hover == b.first || (b.first == H_ADV_BTN && advOpen))
            {
                juce::Path r; r.addRoundedRectangle(b.second + 6, BOT_Y + 6, 204, 40, 5);
                g.setColour(c.withAlpha(0.07f)); g.fillPath(r);
                glowPath(g, r, c, 2.0f, false, 1.2f);
            }
    }
    if (advOpen) drawAdvanced(g);
    // status line (bottom left, above the hint)
    if (status.isNotEmpty())
    {
        const float age = (float) (juce::Time::getMillisecondCounter() - statusTime) / 5000.0f;
        glowText(g, status, 40, 830, 10.5f, c.withAlpha(juce::jlimit(0.0f, 1.0f, 1.6f - 1.6f * age)), 2.0f, 0.12f, true);
    }
}

void SpellEditor::drawAdvanced(juce::Graphics& g)
{
    using namespace lay;
    const auto c = acc();
    const juce::Rectangle<float> panel(PX + 20, SEL_Y - 2, PW - 40, BOT_Y - 12 - (SEL_Y - 2));
    g.setColour(juce::Colour(8, 8, 10).withAlpha(0.96f)); g.fillRoundedRectangle(panel, 10);
    g.setColour(juce::Colour(90, 90, 96)); g.drawRoundedRectangle(panel, 10, 2.5f);
    g.setColour(juce::Colour(40, 40, 44)); g.drawRoundedRectangle(panel.reduced(5), 7, 1.5f);
    { juce::Path r; r.addRoundedRectangle(panel.reduced(9), 5); glowPath(g, r, c.withAlpha(0.6f), 2.0f, false, 1.0f); }
    glowText(g, "ADVANCED", CXP, panel.getY() + 44, 20.0f, c, 3.0f, 0.25f);
    // close
    {
        const float x = panel.getRight() - 30, y = panel.getY() + 30;
        juce::Path p; p.startNewSubPath(x - 7, y - 7); p.lineTo(x + 7, y + 7); p.startNewSubPath(x + 7, y - 7); p.lineTo(x - 7, y + 7);
        glowPath(g, p, hover == H_ADV_CLOSE ? c : juce::Colour(170, 168, 160), hover == H_ADV_CLOSE ? 2.0f : 0.0f, false, 2.0f);
    }
    // which sound
    g.setFont(cinzel(10.0f * 1.28f, 0.2f)); g.setColour(juce::Colour(170, 168, 160));
    g.drawText("FOR THE SOUND", juce::Rectangle<float>(panel.getX() + 24, panel.getY() + 66, 200, 20), juce::Justification::centredLeft, false);
    for (int k = 0; k < 3; ++k)
    {
        const juce::Rectangle<float> r(panel.getX() + 170 + (float) k * 88, panel.getY() + 60, 82, 32);
        const bool on = advTier == k;
        g.setColour(on ? c.withAlpha(0.16f) : juce::Colour(30, 30, 34)); g.fillRoundedRectangle(r, 5);
        g.setColour(on ? c : juce::Colour(80, 80, 86)); g.drawRoundedRectangle(r, 5, on ? 1.6f : 1.0f);
        if (on) glowText(g, SpellProcessor::tierName(k).toUpperCase(), r.getCentreX(), r.getY() + 21, 11.0f, c, 2.0f, 0.15f);
        else { g.setFont(cinzel(11.0f * 1.28f, 0.15f)); g.setColour(juce::Colour(190, 188, 180)); g.drawText(SpellProcessor::tierName(k).toUpperCase(), r, juce::Justification::centred, false); }
    }
    struct Item { int code; const char* title; juce::String sub; };
    juce::String varsSub = varsDone >= 0 && varsDone < varsTotal ? juce::String("saving ") + juce::String(varsDone) + " of " + juce::String(varsTotal) + "..." : juce::String("ten new takes of this sound, one file each");
    const Item items[4] = {
        { H_ADV_PHASES, "SAVE THE PHASES", "charge, cast, flight and impact as separate files" },
        { H_ADV_VARS, "SAVE 10 VARIATIONS", varsSub },
        { H_ADV_LOOP, "SAVE A SEAMLESS LOOP", "4 second loop of the flight, beam or aura" },
        { H_ADV_ALL, "SAVE ALL THREE", "quick, normal and ultimate at once" } };
    for (int i = 0; i < 4; ++i)
    {
        const juce::Rectangle<float> r(panel.getX() + 20, panel.getY() + 108 + (float) i * 70, panel.getWidth() - 40, 60);
        const bool h = hover == items[i].code;
        g.setColour(h ? c.withAlpha(0.10f) : juce::Colour(22, 22, 25)); g.fillRoundedRectangle(r, 6);
        g.setColour(h ? c.withAlpha(0.9f) : juce::Colour(70, 70, 76)); g.drawRoundedRectangle(r, 6, h ? 1.6f : 1.0f);
        glowText(g, items[i].title, r.getX() + 18, r.getY() + 26, 13.0f, h ? c : juce::Colour(214, 210, 200), h ? 2.0f : 0.0f, 0.12f, true);
        g.setFont(cinzel(9.0f * 1.28f, 0.06f)); g.setColour(juce::Colour(150, 148, 142));
        g.drawText(items[i].sub, juce::Rectangle<float>(r.getX() + 18, r.getY() + 33, r.getWidth() - 30, 18), juce::Justification::centredLeft, true);
    }
    // folder
    const juce::Rectangle<float> fr(panel.getX() + 20, panel.getY() + 392, panel.getWidth() - 40, 60);
    g.setColour(juce::Colour(22, 22, 25)); g.fillRoundedRectangle(fr, 6);
    g.setColour(juce::Colour(70, 70, 76)); g.drawRoundedRectangle(fr, 6, 1.0f);
    g.setFont(cinzel(9.0f * 1.28f, 0.15f)); g.setColour(juce::Colour(170, 168, 160));
    g.drawText("FILES GO TO", juce::Rectangle<float>(fr.getX() + 18, fr.getY() + 8, 200, 16), juce::Justification::centredLeft, false);
    g.setFont(juce::Font(juce::FontOptions().withHeight(12.0f))); g.setColour(juce::Colour(214, 210, 200));
    g.drawText(proc.getExportFolder().getFullPathName(), juce::Rectangle<float>(fr.getX() + 18, fr.getY() + 28, fr.getWidth() - 180, 20), juce::Justification::centredLeft, true);
    for (int k = 0; k < 2; ++k)
    {
        const juce::Rectangle<float> b(fr.getRight() - 150 + (float) k * 74, fr.getY() + 14, 66, 32);
        const int code = k == 0 ? H_ADV_OPEN : H_ADV_CHANGE;
        const bool h = hover == code;
        g.setColour(h ? c.withAlpha(0.14f) : juce::Colour(32, 32, 36)); g.fillRoundedRectangle(b, 5);
        g.setColour(h ? c : juce::Colour(90, 90, 96)); g.drawRoundedRectangle(b, 5, 1.2f);
        g.setFont(cinzel(10.0f * 1.28f, 0.1f)); g.setColour(h ? c.interpolatedWith(juce::Colours::white, 0.3f) : juce::Colour(200, 198, 190));
        g.drawText(k == 0 ? "OPEN" : "CHANGE", b, juce::Justification::centred, false);
    }
    g.setFont(cinzel(8.5f * 1.28f, 0.08f)); g.setColour(juce::Colour(130, 128, 122));
    g.drawText("Every sound is made by the plugin itself: free to use in your games and projects.",
               juce::Rectangle<float>(panel.getX() + 20, panel.getBottom() - 40, panel.getWidth() - 40, 24), juce::Justification::centred, true);
}

void SpellEditor::drawCombo(juce::Graphics& g)
{
    using namespace lay;
    const int playing = proc.playingWhat();
    const double clen = proc.comboLength();
    for (int i = 0; i < SpellProcessor::kLanes; ++i)
    {
        const float y = laneY(i);
        const auto ln = proc.getLane(i);
        if (!ln.used)
        {
            g.setFont(cinzel(11.0f * 1.28f, 0.25f)); g.setColour(juce::Colour(110, 108, 104));
            g.drawText("EMPTY  .  PRESS COMBO UNDER A SOUND TO ADD IT", juce::Rectangle<float>(TX0, y, TX1 - TX0, LH), juce::Justification::centred, false);
            continue;
        }
        const auto c = accOf(ln.req.school);
        // header: who is on this layer
        { juce::Path d; d.addEllipse(HX + 15, y + 21, 10, 10); glowPath(g, d, c, 3.0f, true); }
        glowText(g, kSchoolTitle[juce::jlimit(0, 7, ln.req.school)], HX + 18, y + 54, 9.5f, c, 1.5f, 0.15f, true);
        g.setFont(cinzel(8.5f * 1.28f, 0.08f)); g.setColour(juce::Colour(190, 188, 180));
        g.drawText(juce::String(sb::SpellRenderer::spellName(ln.req.school, ln.req.form)).toUpperCase() + "  .  " + SpellProcessor::tierName(ln.req.tier).toUpperCase(),
                   juce::Rectangle<float>(HX + 18, y + 60, HW - 26, 16), juce::Justification::centredLeft, true);
        if (ln.mute) { drawStudGlow(g, HX + 34, y + 104, 16, juce::Colour(255, 120, 90), 1.0f); glowText(g, "M", HX + 34, y + 109, 13, juce::Colour(255, 140, 110), 2, 0, false); }
        if (ln.solo) { drawStudGlow(g, HX + 78, y + 104, 16, juce::Colour(255, 215, 120), 1.0f); glowText(g, "S", HX + 78, y + 109, 13, juce::Colour(255, 220, 140), 2, 0, false); }
        if (hover == H_C_MUTE + i) drawStudGlow(g, HX + 34, y + 104, 16, c, 0.6f);
        if (hover == H_C_SOLO + i) drawStudGlow(g, HX + 78, y + 104, 16, c, 0.6f);
        drawKnobValue(g, HX + 165, y + 90, 22, (ln.volDb + 30.0f) / 36.0f, c);
        // the clip
        if (ln.snd)
        {
            const float x0 = tx(ln.offset), x1 = std::min(TX1 - 2.0f, tx(ln.offset + ln.snd->seconds()));
            const juce::Rectangle<float> r(x0 + 2, y + 10, std::max(20.0f, x1 - x0 - 4), LH - 20);
            g.setColour(c.withAlpha(hover == H_C_CLIP + i || pressed == H_C_CLIP + i ? 0.16f : 0.09f)); g.fillRoundedRectangle(r, 5);
            { juce::Path b; b.addRoundedRectangle(r.reduced(3), 5); glowPath(g, b, c, 3.0f, false, 1.4f); }
            const double pos = playing == 10 && clen > 0 ? (proc.playPosition() * clen - ln.offset) / ln.snd->seconds() : -1.0;
            drawWave(g, laneWaves[(size_t) i], juce::Rectangle<float>(r.getX() + 8, r.getY() + 30, tx(ln.offset + ln.snd->seconds()) - x0 - 16, r.getHeight() - 38), c, -1.0, r.getX(), r.getRight());
            juce::ignoreUnused(pos);
            glowText(g, juce::String(sb::SpellRenderer::spellName(ln.req.school, ln.req.form)).toUpperCase() + "  .  " + SpellProcessor::tierName(ln.req.tier).toUpperCase(),
                     r.getX() + 12, r.getY() + 22, 10.0f, c, 1.5f, 0.08f, true);
            if (r.getWidth() > 60)
            {
                const float cx = r.getRight() - 16, cy = r.getY() + 16;
                juce::Path p; p.startNewSubPath(cx - 5, cy - 5); p.lineTo(cx + 5, cy + 5); p.startNewSubPath(cx + 5, cy - 5); p.lineTo(cx - 5, cy + 5);
                glowPath(g, p, hover == H_C_X + i ? juce::Colours::white : c, hover == H_C_X + i ? 2.0f : 0.0f, false, 1.8f);
            }
        }
        else if (ln.busy)
            glowText(g, "CASTING", (TX0 + TX1) / 2, y + LH / 2 + 5, 11.0f, c, 2.0f, 0.2f);
    }
    // playhead + time
    if (playing == 10 && clen > 0)
    {
        const float x = tx(proc.playPosition() * clen);
        g.setColour(juce::Colours::white.withAlpha(0.9f)); g.drawLine(x, LY0 - 30, x, laneY(3) + LH, 1.6f);
    }
    {
        auto fmt = [](double t) { const int cs = (int) std::lround(t * 100.0); return juce::String(cs / 6000).paddedLeft('0', 2) + ":" + juce::String((cs / 100) % 60).paddedLeft('0', 2) + "." + juce::String(cs % 100).paddedLeft('0', 2); };
        const double now = playing == 10 ? proc.playPosition() * clen : 0.0;
        glowText(g, fmt(now) + "   /   " + fmt(clen), 520, 834, 14.0f, juce::Colour(242, 204, 140), 2.0f, 0.05f);
    }
    // button hovers
    const juce::Colour hc(230, 225, 210);
    auto hov = [&](int code, juce::Rectangle<float> r)
    {
        if (hover != code) return;
        juce::Path p; p.addRoundedRectangle(r, 6);
        g.setColour(hc.withAlpha(pressed == code ? 0.12f : 0.06f)); g.fillPath(p);
        glowPath(g, p, hc, 2.0f, false, 1.2f);
    };
    hov(H_C_BACK, { 1234, 36, 166, 44 }); hov(H_C_PLAY, { 44, 800, 210, 54 }); hov(H_C_STOP, { 284, 798, 104, 58 });
    hov(H_C_MIX, { 868, 798, 250, 58 }); hov(H_C_LAYERS, { 1146, 798, 252, 58 });
    if (playing == 10) { juce::Path p; p.addRoundedRectangle(44, 800, 210, 54, 6); glowPath(g, p, juce::Colour(242, 204, 140), 3.0f, false, 1.4f); }
    if (status.isNotEmpty())
    {
        const float age = (float) (juce::Time::getMillisecondCounter() - statusTime) / 5000.0f;
        glowText(g, status, 745, 834, 10.0f, juce::Colour(242, 204, 140).withAlpha(juce::jlimit(0.0f, 1.0f, 1.6f - 1.6f * age)), 1.5f, 0.1f);
    }
}

// ------------------------------------------------------------------ hit testing
int SpellEditor::hitTest(juce::Point<float> p) const
{
    using namespace lay;
    auto inCircle = [&](float cx, float cy, float r) { return p.getDistanceFrom({ cx, cy }) <= r; };
    auto inRect = [&](float x, float y, float w, float h) { return juce::Rectangle<float>(x, y, w, h).contains(p); };
    if (page == Page::Combo)
    {
        if (inRect(1226, 28, 182, 60)) return H_C_BACK;
        if (inRect(34, 790, 230, 74)) return H_C_PLAY;
        if (inRect(276, 790, 120, 74)) return H_C_STOP;
        if (inRect(860, 790, 266, 74)) return H_C_MIX;
        if (inRect(1138, 790, 268, 74)) return H_C_LAYERS;
        for (int i = 0; i < SpellProcessor::kLanes; ++i)
        {
            const float y = laneY(i);
            const auto ln = proc.getLane(i);
            if (!ln.used) continue;
            if (inCircle(HX + 34, y + 104, 16)) return H_C_MUTE + i;
            if (inCircle(HX + 78, y + 104, 16)) return H_C_SOLO + i;
            if (inCircle(HX + 165, y + 90, 30)) return H_C_VOL + i;
            if (ln.snd)
            {
                const float x0 = tx(ln.offset), x1 = std::min(TX1 - 2.0f, tx(ln.offset + ln.snd->seconds()));
                const juce::Rectangle<float> r(x0 + 2, y + 10, std::max(20.0f, x1 - x0 - 4), LH - 20);
                if (r.getWidth() > 60 && inCircle(r.getRight() - 16, r.getY() + 16, 10)) return H_C_X + i;
                if (r.contains(p)) return H_C_CLIP + i;
            }
        }
        return H_NONE;
    }
    if (advOpen)
    {
        const juce::Rectangle<float> panel(PX + 20, SEL_Y - 2, PW - 40, BOT_Y - 12 - (SEL_Y - 2));
        if (panel.contains(p))
        {
            if (inCircle(panel.getRight() - 30, panel.getY() + 30, 14)) return H_ADV_CLOSE;
            for (int k = 0; k < 3; ++k) if (juce::Rectangle<float>(panel.getX() + 170 + (float) k * 88, panel.getY() + 60, 82, 32).contains(p)) return H_ADV_TIER + k;
            for (int i = 0; i < 4; ++i) if (juce::Rectangle<float>(panel.getX() + 20, panel.getY() + 108 + (float) i * 70, panel.getWidth() - 40, 60).contains(p)) return H_ADV_PHASES + i;
            const juce::Rectangle<float> fr(panel.getX() + 20, panel.getY() + 392, panel.getWidth() - 40, 60);
            for (int k = 0; k < 2; ++k) if (juce::Rectangle<float>(fr.getRight() - 150 + (float) k * 74, fr.getY() + 14, 66, 32).contains(p)) return k == 0 ? H_ADV_OPEN : H_ADV_CHANGE;
            return H_NONE;
        }
    }
    // the seal
    {
        const float dx = p.x - MED_X, dy = p.y - MED_Y, r = std::sqrt(dx * dx + dy * dy);
        if (r > 262 && r < 414)
        {
            float a = juce::radiansToDegrees(std::atan2(dy, dx)); // screen angle, y down
            int best = 0; float bd = 1e9f;
            for (int i = 0; i < 8; ++i) { float d = std::fmod(std::abs(a - (-112.5f + 45.0f * (float) i)) + 720.0f, 360.0f); d = std::min(d, 360.0f - d); if (d < bd) { bd = d; best = i; } }
            return H_SECTOR + best;
        }
    }
    if (inCircle(PX + 58, SEL_Y + SEL_H / 2, 26)) return H_PREV;
    if (inCircle(PX + PW - 58, SEL_Y + SEL_H / 2, 26)) return H_NEXT;
    if (inCircle(KNW, KNY, KR + 16)) return H_KNOB_W;
    if (inCircle(KNC, KNY, KR + 16)) return H_KNOB_C;
    if (inRect(PX + 20, CAST_Y - 2, PW - 40, 74)) return H_CAST;
    for (int k = 0; k < 3; ++k)
    {
        const float sx = slotX(k);
        for (int j = 0; j < 4; ++j)
            if (inCircle(sx + SLOT_W / 2 + OFFS[j], BTN_Y, BTN_R + 2))
                return (j == 0 ? H_SLOT_PLAY : j == 1 ? H_SLOT_NEW : j == 2 ? H_SLOT_DRAG : H_SLOT_ADD) + k;
        if (inRect(sx + 14, SLOT_Y + 38, SLOT_W - 28, 66)) return H_SLOT_WAVE + k;
    }
    if (inRect(PX + 22, BOT_Y, 216, 52)) return H_COMBO_BTN;
    if (inRect(PX + 248, BOT_Y, 216, 52)) return H_ADV_BTN;
    return H_NONE;
}

// ------------------------------------------------------------------ mouse
void SpellEditor::mouseMove(const juce::MouseEvent& e)
{
    const int h = hitTest(toDesign(e.position));
    if (h != hover)
    {
        hover = h;
        setMouseCursor(h == H_NONE ? juce::MouseCursor::NormalCursor
                       : (h == H_SLOT_DRAG || (h >= H_C_CLIP && h < H_C_CLIP + 4)) ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::PointingHandCursor);
        if (h >= H_SECTOR && h < H_SECTOR + 8) say(juce::String(kSchoolTitle[h - H_SECTOR]) + "  -  click to choose");
        else if (h >= H_SLOT_DRAG && h < H_SLOT_DRAG + 3) say("drag onto a track, or click to save the file");
        else if (h >= H_SLOT_ADD && h < H_SLOT_ADD + 3) say("add this sound to COMBO");
        else if (h >= H_SLOT_NEW && h < H_SLOT_NEW + 3) say("make a new " + SpellProcessor::tierName(h - H_SLOT_NEW).toLowerCase() + " sound, the others stay");
        else if (h == H_C_MIX || h == H_C_LAYERS) say("click to save, or drag onto your tracks");
        repaint();
    }
}

void SpellEditor::mouseExit(const juce::MouseEvent&) { if (hover != H_NONE) { hover = H_NONE; repaint(); } }

void SpellEditor::mouseDown(const juce::MouseEvent& e)
{
    downPos = toDesign(e.position);
    pressed = hitTest(downPos);
    dragStarted = false;
    if (pressed == H_KNOB_W) downValue = proc.getWeight();
    else if (pressed == H_KNOB_C) downValue = proc.getCharacter();
    else if (pressed >= H_C_VOL && pressed < H_C_VOL + 4) downValue = proc.getLane(pressed - H_C_VOL).volDb;
    else if (pressed >= H_C_CLIP && pressed < H_C_CLIP + 4) downOffset = proc.getLane(pressed - H_C_CLIP).offset;
    repaint();
}

void SpellEditor::dragFiles(const juce::Array<juce::File>& files)
{
    juce::StringArray paths;
    for (auto& f : files) if (f.existsAsFile()) paths.add(f.getFullPathName());
    if (paths.isEmpty()) { say("could not write the file"); return; }
    dragStarted = true;
    juce::DragAndDropContainer::performExternalDragDropOfFiles(paths, false, this);
}

void SpellEditor::mouseDrag(const juce::MouseEvent& e)
{
    const auto p = toDesign(e.position);
    const float dy = downPos.y - p.y, dx = p.x - downPos.x;
    const float fine = e.mods.isShiftDown() ? 0.25f : 1.0f;
    if (pressed == H_KNOB_W || pressed == H_KNOB_C)
    {
        const float v = juce::jlimit(0.0f, 1.0f, downValue + dy / 220.0f * fine);
        if (pressed == H_KNOB_W) { proc.setWeight(v); say("WEIGHT  " + juce::String(juce::roundToInt(v * 100)) + " %   (light - heavy)"); }
        else { proc.setCharacter(v); say("CHARACTER  " + juce::String(juce::roundToInt(v * 100)) + " %   (clean - dark)"); }
        repaint();
        return;
    }
    if (pressed >= H_C_VOL && pressed < H_C_VOL + 4)
    {
        const float db = juce::jlimit(-30.0f, 6.0f, downValue + dy / 220.0f * 36.0f * fine);
        proc.setLaneVol(pressed - H_C_VOL, db);
        say("VOLUME  " + juce::String(db, 1) + " dB");
        return;
    }
    if (pressed >= H_C_CLIP && pressed < H_C_CLIP + 4)
    {
        double off = downOffset + (double) dx / (lay::TX1 - lay::TX0) * lay::SEC;
        off = std::round(off * 100.0) / 100.0;
        proc.setLaneOffset(pressed - H_C_CLIP, off);
        dragStarted = true;
        say("starts at " + juce::String(juce::jlimit(0.0, 6.5, off), 2) + " s");
        return;
    }
    if (dragStarted || e.getDistanceFromDragStart() < 6) return;
    if (pressed >= H_SLOT_DRAG && pressed < H_SLOT_DRAG + 3) { dragFiles({ proc.exportSlot(pressed - H_SLOT_DRAG) }); return; }
    if (pressed == H_C_MIX) { dragFiles({ proc.exportComboMix() }); return; }
    if (pressed == H_C_LAYERS) { dragFiles(proc.exportComboLayers()); return; }
}

void SpellEditor::mouseUp(const juce::MouseEvent& e)
{
    const int h = hitTest(toDesign(e.position));
    const int was = pressed;
    pressed = H_NONE;
    if (was == H_KNOB_W || was == H_KNOB_C) { proc.knobsChanged(); repaint(); return; }
    if (dragStarted || h != was) { dragStarted = false; repaint(); return; }
    juce::Component::SafePointer<SpellEditor> safe(this);
    auto saved = [this](const juce::File& f) { if (f.existsAsFile()) say("saved  " + f.getFileName()); else say("could not save the file"); };

    if (h >= H_SECTOR && h < H_SECTOR + 8) { proc.setSchool(h - H_SECTOR); loadBackground(); say(juce::String(kSchoolTitle[h - H_SECTOR])); }
    else if (h == H_PREV) proc.setSpell(proc.getSpell() - 1);
    else if (h == H_NEXT) proc.setSpell(proc.getSpell() + 1);
    else if (h == H_CAST) { proc.cast(); say("casting  " + proc.spellName().toUpperCase()); }
    else if (h >= H_SLOT_PLAY && h < H_SLOT_PLAY + 3) { const int k = h - H_SLOT_PLAY; if (proc.playingWhat() == k) proc.stop(); else proc.play(k); advTier = k; }
    else if (h >= H_SLOT_WAVE && h < H_SLOT_WAVE + 3) { const int k = h - H_SLOT_WAVE; if (proc.playingWhat() == k) proc.stop(); else proc.play(k); advTier = k; }
    else if (h >= H_SLOT_NEW && h < H_SLOT_NEW + 3) proc.reroll(h - H_SLOT_NEW);
    else if (h >= H_SLOT_DRAG && h < H_SLOT_DRAG + 3) saved(proc.exportSlot(h - H_SLOT_DRAG));
    else if (h >= H_SLOT_ADD && h < H_SLOT_ADD + 3)
    {
        const int lane = proc.addToCombo(h - H_SLOT_ADD);
        say(lane >= 0 ? "added to COMBO  -  layer " + juce::String(lane + 1) : juce::String("COMBO is full: remove a layer first"));
    }
    else if (h == H_COMBO_BTN) { page = Page::Combo; advOpen = false; proc.stop(); }
    else if (h == H_ADV_BTN || h == H_ADV_CLOSE) advOpen = !advOpen;
    else if (h >= H_ADV_TIER && h < H_ADV_TIER + 3) advTier = h - H_ADV_TIER;
    else if (h == H_ADV_PHASES) { const auto fs = proc.exportPhases(advTier); say(fs.isEmpty() ? juce::String("nothing to save yet") : "saved " + juce::String(fs.size()) + " phase files"); }
    else if (h == H_ADV_VARS)
    {
        varsDone = 0; varsTotal = 10;
        proc.exportVariationsAsync(advTier, 10, [safe](int done, int total, bool finished)
        {
            if (safe == nullptr) return;
            safe->varsDone = finished ? -1 : done; safe->varsTotal = total;
            if (finished) { safe->say("saved 10 variations"); safe->proc.getExportFolder().revealToUser(); }
            safe->repaint();
        });
    }
    else if (h == H_ADV_LOOP) saved(proc.exportLoop(advTier, 4.0));
    else if (h == H_ADV_ALL) { const auto fs = proc.exportAllThree(); say("saved " + juce::String(fs.size()) + " files"); }
    else if (h == H_ADV_OPEN) { proc.getExportFolder().createDirectory(); proc.getExportFolder().revealToUser(); }
    else if (h == H_ADV_CHANGE)
    {
        chooser = std::make_unique<juce::FileChooser>("Choose where the WAV files go", proc.getExportFolder(), "*");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe](const juce::FileChooser& fc)
        {
            if (safe == nullptr || !fc.getResult().isDirectory()) return;
            safe->proc.setExportFolder(fc.getResult());
            safe->repaint();
        });
    }
    else if (h == H_C_BACK) { page = Page::Main; proc.stop(); }
    else if (h == H_C_PLAY) { if (proc.lanesUsed() == 0) say("COMBO is empty: press + under a sound first"); else proc.playCombo(); }
    else if (h == H_C_STOP) proc.stop();
    else if (h == H_C_MIX) { const auto f = proc.exportComboMix(); saved(f); if (f.existsAsFile()) f.revealToUser(); }
    else if (h == H_C_LAYERS) { const auto fs = proc.exportComboLayers(); say("saved " + juce::String(fs.size()) + " layer files"); if (!fs.isEmpty()) fs[0].revealToUser(); }
    else if (h >= H_C_X && h < H_C_X + 4) proc.removeLane(h - H_C_X);
    else if (h >= H_C_MUTE && h < H_C_MUTE + 4) { const auto ln = proc.getLane(h - H_C_MUTE); proc.setLaneMute(h - H_C_MUTE, !ln.mute); }
    else if (h >= H_C_SOLO && h < H_C_SOLO + 4) { const auto ln = proc.getLane(h - H_C_SOLO); proc.setLaneSolo(h - H_C_SOLO, !ln.solo); }
    repaint();
}

void SpellEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    const int h = hitTest(toDesign(e.position));
    if (h == H_KNOB_W) { proc.setWeight(0.5f); proc.knobsChanged(); }
    else if (h == H_KNOB_C) { proc.setCharacter(0.4f); proc.knobsChanged(); }
    else if (h >= H_C_VOL && h < H_C_VOL + 4) proc.setLaneVol(h - H_C_VOL, 0.0f);
    repaint();
}

void SpellEditor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int h = hitTest(toDesign(e.position));
    const float d = (w.isReversed ? -w.deltaY : w.deltaY) * 0.25f;
    if (h == H_KNOB_W) { proc.setWeight(proc.getWeight() + d); proc.knobsChanged(); }
    else if (h == H_KNOB_C) { proc.setCharacter(proc.getCharacter() + d); proc.knobsChanged(); }
    else if (h >= H_C_VOL && h < H_C_VOL + 4) { const auto ln = proc.getLane(h - H_C_VOL); proc.setLaneVol(h - H_C_VOL, ln.volDb + d * 20.0f); }
    repaint();
}
