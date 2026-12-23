#include "PluginProcessor.h"
#include "PluginEditor.h"

SpellProcessor::SpellProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    exportFolder = juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("Spell Builder");
    for (auto& m : midiSlot) m.store(nullptr);
    for (int k = 0; k < 3; ++k) seeds[(size_t) k] = newSeed();
    for (int k = 0; k < 3; ++k) startRender(k, seeds[(size_t) k]);
    startTimer(1000);
}

SpellProcessor::~SpellProcessor()
{
    stopTimer();
    pool.removeAllJobs(true, 4000);
}

uint64_t SpellProcessor::newSeed()
{
    auto& r = juce::Random::getSystemRandom();
    return (uint64_t) r.nextInt64() ^ ((uint64_t) juce::Time::getHighResolutionTicks() << 17);
}

sb::SpellRequest SpellProcessor::requestFor(int tier, uint64_t seed) const
{
    sb::SpellRequest q;
    q.school = school; q.power = power; q.tier = tier;
    q.weight = weight; q.character = character; q.seed = seed;
    return q;
}

// ------------------------------------------------------------------ audio
void SpellProcessor::prepareToPlay(double sampleRate, int)
{
    if (sampleRate > 8000.0 && std::abs(sampleRate - renderSr) > 1.0)
    {
        renderSr = sampleRate;
        std::array<uint64_t, 3> s;
        { std::lock_guard<std::mutex> l(dataLock); s = seeds; }
        for (int k = 0; k < 3; ++k) startRender(k, s[(size_t) k]);
        for (int i = 0; i < kLanes; ++i) startLaneRender(i);
    }
}

bool SpellProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void SpellProcessor::startVoice(const sb::SpellSound* s, float gain, int id)
{
    const juce::SpinLock::ScopedLockType sl(voiceLock);
    if (voices[0].s != nullptr) { voices[1] = voices[0]; voices[1].releasing = true; }
    voices[0] = Voice { s, 0, gain, 1.0f, false };
    playingSound.store(s); playingPos.store(0); playingId.store(s != nullptr ? id : -1);
}

void SpellProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    const int n = buffer.getNumSamples();
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (!m.isNoteOn()) continue;
        const int pc = m.getNoteNumber() % 12;
        const int k = pc == 0 ? 0 : (pc == 4 ? 2 : 1); // C = SHORT, E = LONG, every other key = MEDIUM
        if (const auto* s = midiSlot[(size_t) k].load())
            startVoice(s, juce::jlimit(0.1f, 1.0f, m.getFloatVelocity() * 1.2f), k);
    }
    const juce::SpinLock::ScopedTryLockType tl(voiceLock);
    if (!tl.isLocked()) return;
    float* L = buffer.getWritePointer(0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
    const float fadeStep = (float) (1.0 / (0.015 * getSampleRate() + 1.0));
    for (int v = 0; v < 2; ++v)
    {
        Voice& vc = voices[(size_t) v];
        if (vc.s == nullptr) continue;
        const auto& sl = vc.s->L; const auto& sr = vc.s->R;
        const int len = (int) sl.size();
        for (int i = 0; i < n; ++i)
        {
            if (vc.pos >= len) break;
            if (vc.releasing) { vc.fade -= fadeStep; if (vc.fade <= 0.0f) { vc.pos = len; break; } }
            const float g = vc.gain * vc.fade;
            if (R != nullptr) { L[i] += sl[(size_t) vc.pos] * g; R[i] += sr[(size_t) vc.pos] * g; }
            else L[i] += 0.5f * (sl[(size_t) vc.pos] + sr[(size_t) vc.pos]) * g;
            ++vc.pos;
        }
        if (vc.pos >= len)
        {
            if (v == 0) { playingId.store(-1); playingSound.store(nullptr); }
            vc.s = nullptr;
        }
        else if (v == 0) playingPos.store(vc.pos);
    }
}

double SpellProcessor::playPosition() const
{
    const auto* s = playingSound.load();
    if (s == nullptr || s->L.empty()) return 0.0;
    return juce::jlimit(0.0, 1.0, (double) playingPos.load() / (double) s->L.size());
}

void SpellProcessor::keepAlive(const std::shared_ptr<const sb::SpellSound>& s)
{
    if (!s) return;
    std::lock_guard<std::mutex> l(keepLock);
    for (auto& k : keep) if (k.first == s) { k.second = juce::Time::getMillisecondCounter(); return; }
    keep.push_back({ s, juce::Time::getMillisecondCounter() });
}

void SpellProcessor::timerCallback()
{
    // free sounds nobody can hear any more (never on the audio thread)
    const sb::SpellSound* busy[5] = { nullptr, nullptr, nullptr, nullptr, nullptr };
    {
        const juce::SpinLock::ScopedLockType sl(voiceLock);
        busy[0] = voices[0].s; busy[1] = voices[1].s;
    }
    for (int k = 0; k < 3; ++k) busy[2 + k] = midiSlot[(size_t) k].load();
    std::vector<std::shared_ptr<const sb::SpellSound>> dropping;
    {
        std::lock_guard<std::mutex> l(keepLock);
        const auto now = juce::Time::getMillisecondCounter();
        for (size_t i = 0; i < keep.size();)
        {
            const auto* p = keep[i].first.get();
            const bool inUse = std::find(std::begin(busy), std::end(busy), p) != std::end(busy);
            if (!inUse && keep[i].first.use_count() == 1 && now - keep[i].second > 8000) { dropping.push_back(keep[i].first); keep.erase(keep.begin() + (long) i); }
            else ++i;
        }
    }
    dropping.clear();
}

// ------------------------------------------------------------------ picking
// projects saved with the old eight schools open on the nearest side
static int sideFor(int s) { return s == sb::LIGHT || s == sb::HOLY || s == sb::NATURE || s == sb::ARCANE ? sb::LIGHT : sb::DARK; }

void SpellProcessor::setSchool(int s)
{
    s = sideFor(s);
    if (s == school) return;
    school = s;
    knobsChanged();
}

void SpellProcessor::setPower(int p)
{
    p = p > 0 ? 1 : 0;
    if (p == power) return;
    power = p;
    knobsChanged();
}

void SpellProcessor::knobsChanged()
{
    std::array<uint64_t, 3> s;
    { std::lock_guard<std::mutex> l(dataLock); s = seeds; }
    for (int k = 0; k < 3; ++k) startRender(k, s[(size_t) k]);
}

void SpellProcessor::cast()
{
    std::array<uint64_t, 3> s;
    { std::lock_guard<std::mutex> l(dataLock); for (auto& v : seeds) v = newSeed(); s = seeds; }
    for (int k = 0; k < 3; ++k) startRender(k, s[(size_t) k]);
}

void SpellProcessor::reroll(int k)
{
    if (k < 0 || k > 2) return;
    uint64_t s;
    { std::lock_guard<std::mutex> l(dataLock); seeds[(size_t) k] = newSeed(); s = seeds[(size_t) k]; }
    startRender(k, s);
}

void SpellProcessor::startRender(int k, uint64_t seed)
{
    int token;
    const sb::SpellRequest req = requestFor(k, seed);
    const double sr = renderSr;
    {
        std::lock_guard<std::mutex> l(dataLock);
        token = ++slotToken[(size_t) k];
        slots[(size_t) k].busy = true;
    }
    ++version;
    pool.addJob([this, k, token, req, sr]()
    {
        {
            std::lock_guard<std::mutex> l(dataLock);
            if (token != slotToken[(size_t) k]) return; // something newer was asked for already
        }
        sb::SpellRenderer r(sr);
        auto snd = std::make_shared<const sb::SpellSound>(r.render(req));
        std::shared_ptr<const sb::SpellSound> old;
        {
            std::lock_guard<std::mutex> l(dataLock);
            if (token != slotToken[(size_t) k]) return;
            old = slots[(size_t) k].snd;
            slots[(size_t) k].snd = snd;
            slots[(size_t) k].req = req;
            slots[(size_t) k].busy = false;
        }
        keepAlive(snd);
        if (old) keepAlive(old);
        midiSlot[(size_t) k].store(snd.get());
        ++version;
    });
}

SpellProcessor::SlotView SpellProcessor::getSlot(int k) const
{
    std::lock_guard<std::mutex> l(dataLock);
    return slots[(size_t) juce::jlimit(0, 2, k)];
}

bool SpellProcessor::anyBusy() const
{
    std::lock_guard<std::mutex> l(dataLock);
    for (auto& s : slots) if (s.busy) return true;
    for (auto& s : lanes) if (s.busy) return true;
    return false;
}

void SpellProcessor::play(int k)
{
    auto s = getSlot(k).snd;
    if (!s) return;
    keepAlive(s);
    startVoice(s.get(), 1.0f, k);
}

void SpellProcessor::stop()
{
    const juce::SpinLock::ScopedLockType sl(voiceLock);
    for (auto& v : voices) if (v.s != nullptr) v.releasing = true;
    playingId.store(-1);
}

// ------------------------------------------------------------------ COMBO
SpellProcessor::Lane SpellProcessor::getLane(int i) const
{
    std::lock_guard<std::mutex> l(dataLock);
    return lanes[(size_t) juce::jlimit(0, kLanes - 1, i)];
}

int SpellProcessor::lanesUsed() const
{
    std::lock_guard<std::mutex> l(dataLock);
    int n = 0; for (auto& x : lanes) if (x.used) ++n;
    return n;
}

int SpellProcessor::addToCombo(int slot)
{
    const auto sv = getSlot(slot);
    if (!sv.snd) return -1;
    std::lock_guard<std::mutex> l(dataLock);
    for (int i = 0; i < kLanes; ++i)
        if (!lanes[(size_t) i].used)
        {
            Lane& ln = lanes[(size_t) i];
            ln = Lane();
            ln.used = true; ln.snd = sv.snd; ln.req = sv.req;
            ++version;
            return i;
        }
    return -1;
}

void SpellProcessor::removeLane(int i)
{
    std::lock_guard<std::mutex> l(dataLock);
    if (i < 0 || i >= kLanes) return;
    ++laneToken[(size_t) i];
    lanes[(size_t) i] = Lane();
    ++version;
}

void SpellProcessor::clearCombo() { for (int i = 0; i < kLanes; ++i) removeLane(i); }
void SpellProcessor::setLaneOffset(int i, double sec) { std::lock_guard<std::mutex> l(dataLock); if (i >= 0 && i < kLanes) lanes[(size_t) i].offset = juce::jlimit(0.0, kMaxOffset, sec); ++version; }
void SpellProcessor::setLaneVol(int i, float db) { std::lock_guard<std::mutex> l(dataLock); if (i >= 0 && i < kLanes) lanes[(size_t) i].volDb = juce::jlimit(-30.0f, 6.0f, db); ++version; }
void SpellProcessor::setLaneMute(int i, bool m) { std::lock_guard<std::mutex> l(dataLock); if (i >= 0 && i < kLanes) lanes[(size_t) i].mute = m; ++version; }
void SpellProcessor::setLaneSolo(int i, bool s) { std::lock_guard<std::mutex> l(dataLock); if (i >= 0 && i < kLanes) lanes[(size_t) i].solo = s; ++version; }

void SpellProcessor::startLaneRender(int i)
{
    sb::SpellRequest req; int token; const double sr = renderSr;
    {
        std::lock_guard<std::mutex> l(dataLock);
        if (!lanes[(size_t) i].used) return;
        req = lanes[(size_t) i].req;
        token = ++laneToken[(size_t) i];
        lanes[(size_t) i].busy = true;
    }
    pool.addJob([this, i, token, req, sr]()
    {
        sb::SpellRenderer r(sr);
        auto snd = std::make_shared<const sb::SpellSound>(r.render(req));
        {
            std::lock_guard<std::mutex> l(dataLock);
            if (token != laneToken[(size_t) i]) return;
            lanes[(size_t) i].snd = snd; lanes[(size_t) i].busy = false;
        }
        keepAlive(snd);
        ++version;
    });
}

std::shared_ptr<const sb::SpellSound> SpellProcessor::mixCombo() const
{
    std::array<Lane, kLanes> ls;
    { std::lock_guard<std::mutex> l(dataLock); ls = lanes; }
    bool anySolo = false; for (auto& x : ls) if (x.used && x.solo) anySolo = true;
    double sr = renderSr; size_t total = 0;
    for (auto& x : ls) if (x.used && x.snd) { sr = x.snd->sr; total = std::max(total, (size_t) std::lround(x.offset * sr) + x.snd->L.size()); }
    auto out = std::make_shared<sb::SpellSound>();
    out->sr = sr;
    if (total == 0) return out;
    out->L.assign(total, 0.0f); out->R.assign(total, 0.0f);
    for (auto& x : ls)
    {
        if (!x.used || !x.snd || x.mute || (anySolo && !x.solo)) continue;
        const float g = juce::Decibels::decibelsToGain(x.volDb);
        const size_t o = (size_t) std::lround(x.offset * sr);
        for (size_t k = 0; k < x.snd->L.size() && o + k < total; ++k) { out->L[o + k] += x.snd->L[k] * g; out->R[o + k] += x.snd->R[k] * g; }
    }
    float pk = 0.0f; for (size_t k = 0; k < total; ++k) pk = std::max(pk, std::max(std::abs(out->L[k]), std::abs(out->R[k])));
    if (pk > 0.891f) { const float g = 0.891f / pk; for (size_t k = 0; k < total; ++k) { out->L[k] *= g; out->R[k] *= g; } }
    return out;
}

double SpellProcessor::comboLength() const
{
    std::lock_guard<std::mutex> l(dataLock);
    double t = 0.0;
    for (auto& x : lanes) if (x.used && x.snd) t = std::max(t, x.offset + x.snd->seconds());
    return t;
}

void SpellProcessor::playCombo()
{
    auto m = mixCombo();
    if (!m || m->L.empty()) return;
    keepAlive(m);
    comboMix = m;
    startVoice(m.get(), 1.0f, 10);
}

// ------------------------------------------------------------------ files
juce::File SpellProcessor::getExportFolder() const { std::lock_guard<std::mutex> l(dataLock); return exportFolder; }
void SpellProcessor::setExportFolder(const juce::File& f) { std::lock_guard<std::mutex> l(dataLock); exportFolder = f; }

juce::File SpellProcessor::uniqueFile(const juce::String& base) const
{
    const juce::File dir = getExportFolder();
    dir.createDirectory();
    const juce::String clean = juce::File::createLegalFileName(base).replaceCharacter(' ', '_');
    juce::File f = dir.getChildFile(clean + ".wav");
    for (int i = 2; f.exists() && i < 10000; ++i) f = dir.getChildFile(clean + "_" + juce::String(i) + ".wav");
    return f;
}

bool SpellProcessor::writeWav(const juce::File& f, const std::vector<float>& l, const std::vector<float>& r, double sr) const
{
    if (l.empty()) return false;
    f.deleteFile();
    std::unique_ptr<juce::FileOutputStream> os(f.createOutputStream());
    if (os == nullptr || os->failedToOpen()) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), sr, 2, 24, {}, 0));
    if (w == nullptr) return false;
    os.release(); // the writer owns the stream now
    juce::AudioBuffer<float> b(2, (int) l.size());
    b.copyFrom(0, 0, l.data(), (int) l.size());
    b.copyFrom(1, 0, r.data(), (int) r.size());
    return w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
}

static juce::String shortId(uint64_t seed) { return juce::String::toHexString((int) (seed & 0xffff)).paddedLeft('0', 4).toUpperCase(); }

juce::String SpellProcessor::fileBase(const sb::SpellRequest& q) { return soundName(q) + "_" + tierName(q.tier) + "_" + shortId(q.seed); }

juce::File SpellProcessor::exportSlot(int k)
{
    const auto s = getSlot(k);
    if (!s.snd) return {};
    const juce::File f = uniqueFile(fileBase(s.req));
    return writeWav(f, s.snd->L, s.snd->R, s.snd->sr) ? f : juce::File();
}

juce::Array<juce::File> SpellProcessor::exportAllThree()
{
    juce::Array<juce::File> out;
    for (int k = 0; k < 3; ++k) { const auto f = exportSlot(k); if (f.existsAsFile()) out.add(f); }
    return out;
}

juce::Array<juce::File> SpellProcessor::exportPhases(int k)
{
    juce::Array<juce::File> out;
    const auto s = getSlot(k);
    if (!s.snd) return out;
    static const char* nm[4] = { "1_Charge", "2_Cast", "3_Body", "4_Tail" };
    const juce::String base = fileBase(s.req) + "_";
    for (int p = 0; p < sb::NumStems; ++p)
    {
        const auto& l = s.snd->sL[(size_t) p]; const auto& r = s.snd->sR[(size_t) p];
        float pk = 0.0f; for (size_t i = 0; i < l.size(); ++i) pk = std::max(pk, std::max(std::abs(l[i]), std::abs(r[i])));
        if (pk < 1.0e-4f) continue; // this spell has no such part
        const juce::File f = uniqueFile(base + nm[p]);
        if (writeWav(f, l, r, s.snd->sr)) out.add(f);
    }
    return out;
}

juce::File SpellProcessor::exportLoop(int k, double seconds)
{
    const auto s = getSlot(k);
    sb::SpellRenderer r(renderSr);
    const auto snd = r.renderLoop(s.snd ? s.req : requestFor(k, seeds[(size_t) k]), seconds);
    const auto& q = s.snd ? s.req : requestFor(k, seeds[(size_t) k]);
    const juce::File f = uniqueFile(fileBase(q) + "_Loop");
    return writeWav(f, snd.L, snd.R, snd.sr) ? f : juce::File();
}

void SpellProcessor::exportVariationsAsync(int k, int count, std::function<void(int, int, bool, juce::File)> progress)
{
    const auto s = getSlot(k);
    const auto base = s.snd ? s.req : requestFor(k, seeds[(size_t) juce::jlimit(0, 2, k)]);
    const double sr = renderSr;
    const juce::String name = fileBase(base).replaceCharacter(' ', '_');
    juce::File dir = getExportFolder().getChildFile(name + "_x" + juce::String(count));
    for (int i = 2; dir.exists() && i < 10000; ++i) dir = getExportFolder().getChildFile(name + "_x" + juce::String(count) + "_" + juce::String(i));
    dir.createDirectory();
    pool.addJob([this, base, sr, count, progress, name, dir]()
    {
        bool ok = dir.isDirectory();
        for (int i = 0; i < count; ++i)
        {
            if (auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob()) if (job->shouldExit()) return; // the plugin is being closed
            sb::SpellRequest q = base; q.micro = i; // 0 is the very sound you hear, 1.. are its close relatives
            sb::SpellRenderer r(sr);
            const auto snd = r.render(q);
            ok = writeWav(dir.getChildFile(name + "_" + juce::String(i + 1).paddedLeft('0', 2) + ".wav"), snd.L, snd.R, snd.sr) && ok;
            const bool last = i + 1 == count;
            juce::MessageManager::callAsync([progress, i, count, last, ok, dir]() { progress(i + 1, count, last, ok ? dir : juce::File()); });
        }
    });
}

juce::File SpellProcessor::exportComboMix()
{
    const auto m = mixCombo();
    if (!m || m->L.empty()) return {};
    const juce::File f = uniqueFile("Spell_Combo_Mix");
    return writeWav(f, m->L, m->R, m->sr) ? f : juce::File();
}

juce::Array<juce::File> SpellProcessor::exportComboLayers()
{
    juce::Array<juce::File> out;
    std::array<Lane, kLanes> ls;
    { std::lock_guard<std::mutex> l(dataLock); ls = lanes; }
    double sr = renderSr; size_t total = 0;
    for (auto& x : ls) if (x.used && x.snd) { sr = x.snd->sr; total = std::max(total, (size_t) std::lround(x.offset * sr) + x.snd->L.size()); }
    if (total == 0) return out;
    for (int i = 0; i < kLanes; ++i)
    {
        const Lane& x = ls[(size_t) i];
        if (!x.used || !x.snd) continue;
        // every layer file is the full length of the combo, starting at 0: drop them on tracks and they line up
        std::vector<float> l(total, 0.0f), r(total, 0.0f);
        const float g = juce::Decibels::decibelsToGain(x.volDb);
        const size_t o = (size_t) std::lround(x.offset * sr);
        for (size_t k = 0; k < x.snd->L.size() && o + k < total; ++k) { l[o + k] = x.snd->L[k] * g; r[o + k] = x.snd->R[k] * g; }
        const juce::File f = uniqueFile("Spell_Combo_Layer" + juce::String(i + 1) + "_" + soundName(x.req) + "_" + tierName(x.req.tier));
        if (writeWav(f, l, r, sr)) out.add(f);
    }
    return out;
}

// ------------------------------------------------------------------ state (saved with the song)
void SpellProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    juce::XmlElement x("SpellBuilder");
    std::lock_guard<std::mutex> l(dataLock);
    x.setAttribute("v", 2);
    x.setAttribute("school", school); x.setAttribute("power", power);
    x.setAttribute("weight", (double) weight); x.setAttribute("character", (double) character);
    for (int k = 0; k < 3; ++k) x.setAttribute("seed" + juce::String(k), juce::String::toHexString((juce::int64) seeds[(size_t) k]));
    x.setAttribute("folder", exportFolder.getFullPathName());
    for (int i = 0; i < kLanes; ++i)
    {
        const Lane& ln = lanes[(size_t) i];
        auto* e = x.createNewChildElement("Lane");
        e->setAttribute("used", ln.used ? 1 : 0);
        if (!ln.used) continue;
        e->setAttribute("school", ln.req.school); e->setAttribute("power", ln.req.power); e->setAttribute("tier", ln.req.tier);
        e->setAttribute("weight", ln.req.weight); e->setAttribute("character", ln.req.character);
        e->setAttribute("seed", juce::String::toHexString((juce::int64) ln.req.seed));
        e->setAttribute("offset", ln.offset); e->setAttribute("vol", (double) ln.volDb);
        e->setAttribute("mute", ln.mute ? 1 : 0); e->setAttribute("solo", ln.solo ? 1 : 0);
    }
    copyXmlToBinary(x, destData);
}

void SpellProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    const auto x = getXmlFromBinary(data, sizeInBytes);
    if (x == nullptr || !x->hasTagName("SpellBuilder")) return;
    std::array<uint64_t, 3> s;
    {
        std::lock_guard<std::mutex> l(dataLock);
        school = sideFor(x->getIntAttribute("school", school));
        power = juce::jlimit(0, 1, x->getIntAttribute("power", 0));
        weight = (float) juce::jlimit(0.0, 1.0, x->getDoubleAttribute("weight", weight));
        character = (float) juce::jlimit(0.0, 1.0, x->getDoubleAttribute("character", character));
        for (int k = 0; k < 3; ++k)
        {
            const auto h = x->getStringAttribute("seed" + juce::String(k));
            if (h.isNotEmpty()) seeds[(size_t) k] = (uint64_t) h.getHexValue64();
        }
        const juce::File f(x->getStringAttribute("folder"));
        if (x->getStringAttribute("folder").isNotEmpty()) exportFolder = f;
        int i = 0;
        for (auto* e : x->getChildWithTagNameIterator("Lane"))
        {
            if (i >= kLanes) break;
            Lane& ln = lanes[(size_t) i];
            ln = Lane();
            ln.used = e->getIntAttribute("used") != 0;
            if (ln.used)
            {
                ln.req.school = sideFor(e->getIntAttribute("school")); ln.req.power = e->getIntAttribute("power", 0); ln.req.tier = e->getIntAttribute("tier");
                ln.req.weight = e->getDoubleAttribute("weight", 0.5); ln.req.character = e->getDoubleAttribute("character", 0.4);
                ln.req.seed = (uint64_t) e->getStringAttribute("seed").getHexValue64();
                ln.offset = juce::jlimit(0.0, kMaxOffset, e->getDoubleAttribute("offset")); ln.volDb = (float) e->getDoubleAttribute("vol");
                ln.mute = e->getIntAttribute("mute") != 0; ln.solo = e->getIntAttribute("solo") != 0;
            }
            ++i;
        }
        s = seeds;
    }
    for (int k = 0; k < 3; ++k) startRender(k, s[(size_t) k]);
    for (int i = 0; i < kLanes; ++i) startLaneRender(i);
    ++version;
}

juce::AudioProcessorEditor* SpellProcessor::createEditor() { return new SpellEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SpellProcessor(); }
