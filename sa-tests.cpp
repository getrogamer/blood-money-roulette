#include "sa_status.hpp"
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <vector>

using namespace RouletteSA;
static void Require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
static Stats Clean() { Stats s; s.valid = true; return s; }

static void TestStatsRead() {
    bool called = false;
    auto source = Clean(); source.Set(CameraCaught, 2);
    auto reader = [&](std::uintptr_t address, void* output, std::size_t bytes) {
        called = true;
        if (address != StatsAddress || bytes != sizeof(source.words)) return false;
        std::memcpy(output, source.words.data(), bytes); return true;
    };
    Require(!ReadStats(0, reader).valid && !called, "null stats never read");
    Require(!ReadStats(0xFFFFFFF0u, reader).valid && !called, "overflowing stats never read");
    auto s = ReadStats(StatsAddress, reader);
    Require(s.valid && s.Get(CameraCaught) == 2, "exact native block decoded");
    Require(!ReadStats(StatsAddress, [](auto, void*, auto) { return false; }).valid,
            "failed read stays invalid");
}

static void TestLiveRules() {
    LiveInputs inputs{1, 0, 0, 0};
    auto stats = Clean();
    Require(AssessLive(stats, inputs).state == State::Possible, "clean mission is provisional");
    for (auto offset : {InnocentsKilled, EnemiesKilled, PoliceKilled, InnocentsWounded,
                       EnemiesWounded, PoliceWounded, FriskFailed, CoverBlown,
                       BodiesFound, UnconsciousBodiesFound}) {
        stats = Clean(); stats.Set(offset, 1);
        Require(AssessLive(stats, inputs).state == State::Lost, "each positive native penalty prevents SA");
    }
    stats = Clean(); stats.Set(TargetBodiesFound, 1);
    for (int difficulty = 0; difficulty < 4; ++difficulty) {
        inputs.difficulty = difficulty;
        Require(AssessLive(stats, inputs).state == (difficulty <= 1 ? State::Possible : State::Lost),
                "target bodies count only on Expert/Professional");
    }
    stats = Clean();
    for (auto offset : {ShotsFired, NoisyShots, Alarms, AccidentKills, TargetsKilled}) stats.Set(offset, 1);
    inputs = {1, 0, 0, 0};
    Require(AssessLive(stats, inputs).state == State::Possible, "shots/alarms/accidents/targets are not standalone SA penalties");
    stats.Set(EnemiesKilled, 1);
    Require(AssessLive(stats, inputs).state == State::Lost, "do not subtract all accident kills from non-target counter");

    stats = Clean(); stats.Set(CameraCaught, 2);
    Require(AssessLive(stats, inputs).state == State::AtRisk, "recording is recoverable");
    stats.Set(CameraCaught, 0);
    Require(AssessLive(stats, inputs).state == State::Possible, "recovering tape restores possibility");
    inputs.witnesses = 1;
    Require(AssessLive(stats, inputs).state == State::AtRisk, "living witnesses are risk");
    inputs.witnesses = -1;
    Require(AssessLive(stats, inputs).state == State::Unknown, "unknown witnesses must not promise clean");
    inputs = {3, 0, 1, 0};
    Require(AssessLive(stats, inputs).state == State::AtRisk, "professional suit must return");
    inputs = {3, 0, 0, 1};
    Require(AssessLive(stats, inputs).state == State::AtRisk, "professional agency weapon must return");
    inputs = {2, 0, 1, 1};
    Require(AssessLive(stats, inputs).state == State::Possible, "gear penalty only Professional");
    inputs = {3, 0, -1, -1};
    Require(AssessLive(stats, inputs).state == State::Possible &&
            AssessLive(stats, inputs).reason.find("checked at exit") != std::string::npos,
            "unknown gear checks explicitly provisional");
    stats.Set(Witnesses, 12); stats.Set(SuitLeft, 1); stats.Set(CustomWeaponsLeft, 9);
    inputs = {3, 0, 0, 0};
    Require(AssessLive(stats, inputs).state == State::Possible, "ignore stale exit-only live statistics");
    Require(AssessLive({}, inputs).state == State::Unknown, "unreadable stats unknown");
    inputs.difficulty = -1;
    Require(AssessLive(stats, inputs).state == State::Unknown, "unknown difficulty unknown");
}

static void TestFinalRules() {
    auto s = Clean();
    Require(!Final(s, false).known, "live zero ratings cannot award SA");
    Require(Final(s, true).known && Final(s, true).silentAssassin, "native final zero axes and no special is SA");
    s.Set(Rating1, 1);
    Require(Final(s, true).known && !Final(s, true).silentAssassin, "stealth axis prevents SA");
    s.Set(Rating1, 0); s.Set(Rating0, 1);
    Require(!Final(s, true).silentAssassin, "violence axis prevents SA");
    s.Set(Rating0, 0); s.Set(SpecialRating, 4);
    Require(!Final(s, true).silentAssassin, "special rating overrides 0x0 title");
    Require(Final(s, true, 0).silentAssassin, "post-function returned special overrides stale stored value");
    s.Set(SpecialRating, 0);
    Require(!Final(s, true, 4).silentAssassin, "returned nonzero special overrides stale stored zero");
    s.Set(Rating0, 7);
    Require(!Final(s, true).known, "invalid axis does not award");
    s.Set(Rating0, 0);
    Require(!Final(s, true, 21).known, "invalid special does not award");
    Require(!Final({}, true).known, "unreadable final does not award");
}

struct Memory {
    std::map<std::uintptr_t, std::uint32_t> words;
    std::map<std::uintptr_t, std::uint8_t> bytes;
    std::map<std::uint32_t, std::uintptr_t> refs;
    bool Read32(std::uintptr_t address, std::uint32_t& out) const {
        auto found = words.find(address); if (found == words.end()) return false;
        out = found->second; return true;
    }
    int Count(std::uintptr_t level = 0x10000) const {
        return ReadLiveWitnesses(level,
            [this](auto address, auto& value) { return Read32(address, value); },
            [this](auto address, std::uint8_t& value) {
                auto f = bytes.find(address); if (f == bytes.end()) return false; value = f->second; return true;
            }, [this](std::uint32_t ref) {
                auto f = refs.find(ref); return f == refs.end() ? std::uintptr_t(0) : f->second;
            });
    }
};
static Memory EmptyTable() {
    Memory m; const auto table = 0x10474;
    m.words[table] = 0x755ADC; m.words[table+4] = 0; m.words[table+8] = 0;
    m.words[table+0x10] = 32; m.words[table+0x14] = 0; m.words[table+0x18] = 1;
    return m;
}
static void TestWitnessRead() {
    auto m = EmptyTable(); Require(m.Count() == 0, "empty witness list");
    m.words[0x10478] = 0x20000; m.words[0x1047C] = 0x20000;
    m.words[0x10488] = 3; m.words[0x20008] = 3; m.words[0x20004] = 0;
    for (unsigned i = 0; i < 3; ++i) {
        m.words[0x20010+i*4] = i+1; m.refs[i+1] = 0x30000+i*0x1000;
        m.bytes[0x305E2+i*0x1000] = std::uint8_t(i);
    }
    Require(m.Count() == 2, "dead excluded, normal and unconscious living witnesses included");
    auto bad = m; bad.refs.erase(2); Require(bad.Count() == -1, "unresolved actor is unknown");
    bad = m; bad.bytes.clear(); Require(bad.Count() == -1, "unsafe actor read is unknown");
    bad = m; bad.words[0x10488] = 4; Require(bad.Count() == -1, "count mismatch is unknown");
    bad = m; bad.words[0x20008] = 33; Require(bad.Count() == -1, "invalid block count is unknown");
    bad = m; bad.words[0x20004] = 0x20000; Require(bad.Count() == -1, "self-cycle rejected");
    bad = m; bad.words[0x10474] = 0; Require(bad.Count() == -1, "wrong native table type rejected");
    bad = m; bad.words[0x10488] = 513; Require(bad.Count() == -1, "witness iteration bounded");
    Require(m.Count(0) == -1 && m.Count(0xFFFFFF00) == -1, "bad level address rejected");
    // Second block verifies exact native block transition and last-block limit.
    m = EmptyTable(); m.words[0x10478] = 0x20000; m.words[0x1047C] = 0x21000;
    m.words[0x10488] = 33; m.words[0x21008] = 1;
    m.words[0x20004] = 0x21000; m.words[0x21004] = 0;
    for (unsigned i = 0; i < 33; ++i) {
        m.words[(i<32 ? 0x20010+i*4 : 0x21010)] = i+1;
        m.refs[i+1] = 0x30000+i*0x1000; m.bytes[0x305E2+i*0x1000] = 1;
    }
    Require(m.Count() == 33, "multiple native blocks counted");
    m.words[0x20004] = 0x20000;
    Require(m.Count() == -1, "multi-block cycle bounded");
}

template<std::size_t N>
static void VerifySignature(const std::vector<std::uint8_t>& data, std::uintptr_t address,
                            const std::uint8_t (&signature)[N]) {
    const auto offset = address - 0x400000;
    Require(offset + N <= data.size(), "signature falls within module");
    Require(std::memcmp(data.data()+offset, signature, N) == 0, "native signature bytes match");
    unsigned matches = 0;
    for (std::size_t i=0; i+N<=data.size(); ++i)
        if (std::memcmp(data.data()+i, signature, N)==0) ++matches;
    Require(matches == 1, "native signature unique");
}

int main(int argc, char** argv) {
    try {
        TestStatsRead(); TestLiveRules(); TestFinalRules(); TestWitnessRead();
        if (argc > 1) {
            std::ifstream input(argv[1], std::ios::binary);
            Require(bool(input), "open module fixture");
            std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(input)), {});
            VerifySignature(data, StatsResetSignatureAddress, StatsResetSignature);
            VerifySignature(data, RatingAddress, RatingSignature);
            VerifySignature(data, SpecialRatingAddress, SpecialRatingSignature);
        }
        std::cout << "Silent Assassin rules, witness reading and native signatures passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
