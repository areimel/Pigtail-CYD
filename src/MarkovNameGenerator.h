// Generates random names based on the statistical weight of letter sequences in a collection of sample names
// Original code by LucidDion

#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include "DeterministicRng.h"

class MarkovNameGenerator
{
public:
    void BuildChains();
    MarkovNameGenerator(const std::vector<std::string>& sampleNames,
                        int order,
                        int minLength,
                        int maxLength);

    // M9: _sampleList is a non-owning pointer into the caller's vector (see below) -- it must
    // not bind to a temporary, whose storage would be gone by the time NextName()/BuildChains()
    // dereference it. Deleting the rvalue-ref overload turns a call like
    // MarkovNameGenerator(std::vector<std::string>{"a","b"}, ...) into a compile error instead
    // of a dangling pointer.
    MarkovNameGenerator(std::vector<std::string>&&, int, int, int) = delete;

    std::string NextName();
    void Reset(std::uint32_t id);

private:
    std::map<std::string, std::vector<char>> _chainDictionary;
    // Non-owning pointer to the caller's sample list (e.g. the static Names::Hindu()
    // vector), instead of copying it, since it is read-only and outlives this object.
    const std::vector<std::string>* _sampleList = nullptr;

    // Bounded "used names" ring buffer (keeps deterministic behavior stable, avoids erase-shifts).
    // Only ever holds at most 1 entry in practice: every call site does Reset(id) (which
    // clears this list) immediately followed by exactly one NextName() call, and NextName()
    // returns as soon as it accepts a candidate, adding it before returning. The ring never
    // reaches capacity within a single NextName() call, so this cap does not affect output.
    static constexpr std::size_t kUsedCap = 24;
    std::vector<std::string> _usedList;   // size <= kUsedCap (when full, we overwrite)
    std::size_t _usedWrite = 0;           // next overwrite slot when full
    bool _usedFull = false;

    // Two RNG streams to reduce sensitivity to rejection/loop behavior.
    DeterministicRng _rngPick;   // sample/start/target length
    DeterministicRng _rngChain;  // letter selection

    int _order = 1;
    int _minLength = 1;
    int _maxLength = 8;

    char GetLetter(const std::string& token);
    bool IsUsed(const std::string& s) const;
    void AddUsed(const std::string& s);
};
