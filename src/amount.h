// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin Core developers
// Copyright (c) 2017-2023 The Zcash developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or https://www.opensource.org/licenses/mit-license.php .

#ifndef BITCOIN_AMOUNT_H
#define BITCOIN_AMOUNT_H

#include "serialize.h"

#include <stdlib.h>
#include <string>

typedef int64_t CAmount;

static const CAmount COIN = 100000000;
static const CAmount CENT = 1000000;

extern const std::string CURRENCY_UNIT;
extern const std::string MINOR_CURRENCY_UNIT;

/** No amount larger than this (in zatoshi) is valid.
 *
 * Note that this constant is *not* the total money supply, which in Zcash
 * currently happens to be less than 21,000,000 ZEC for various reasons, but
 * rather a sanity check. As this sanity check is used by consensus-critical
 * validation code, the exact value of the MAX_MONEY constant is consensus
 * critical; in unusual circumstances like a(nother) overflow bug that allowed
 * for the creation of coins out of thin air modification could lead to a fork.
 * */
/**
 * ===========================================================================
 * ANONCOIN SUPPLY CEILING -- change this one number to move MAX_MONEY.
 * ===========================================================================
 *
 * Anoncoin's emission does not converge: after the five front-loaded halvings
 * finish at height 420,000 the chain pays a flat 10,000 ANON per block for
 * ever (see consensus/params.h). Supply is therefore unbounded in principle
 * and MAX_MONEY is a representability limit rather than a monetary cap.
 *
 * zcashd tracks chain supply in a signed 64-bit CAmount of zatoshi, so the
 * hard representable ceiling is INT64_MAX = 9,223,372,036,854,775,807 zat,
 * i.e. ~92.23e9 ANON. 90e9 ANON stays safely below that.
 *
 * SUPPLY TIMELINE: year one emits ~40.69e9 ANON of block subsidy plus the
 * 1e9 ANON premine, so ~41.69e9 ANON in total. The 10,000/block tail then
 * adds ~4.2e9 ANON per year (1,152 blocks/day at 75s spacing). The 90e9
 * ceiling is therefore reached roughly 11.5 years after launch, and the
 * network WILL need a hard fork before then: either to raise this constant
 * (there is only ~2.2e9 ANON of headroom left under INT64_MAX) or to widen
 * CAmount. This horizon is accepted, not overlooked.
 *
 * Other code is pinned to this value and must move with it:
 *   - WEIGHT_RATIO_SCALE in zip317.h must stay strictly above MAX_MONEY.
 *   - Two places in main.cpp add several in-range CAmounts together, which no
 *     longer fits in an int64 at this ceiling, and so accumulate in int128_t:
 *     the pool-sum consistency check in ConnectBlock, and ComputePoolDeltas.
 *     Any new code that sums money must do the same or check before adding.
 *   - librustzcash enforces its own, much smaller bound on every value it
 *     parses; see Consensus::MAX_TRANSPARENT_OUTPUT in consensus/params.h.
 */
static const CAmount MAX_MONEY_COINS = 90000000000LL;
static const CAmount MAX_MONEY = MAX_MONEY_COINS * COIN;
static_assert(MAX_MONEY_COINS > 0 && MAX_MONEY / COIN == MAX_MONEY_COINS,
    "MAX_MONEY overflows CAmount; MAX_MONEY_COINS must stay below INT64_MAX / COIN (~92.23e9)");
inline bool MoneyRange(const CAmount& nValue) { return (nValue >= 0 && nValue <= MAX_MONEY); }
inline bool MoneyDeltaRange(const CAmount& nValue) { return (nValue >= -MAX_MONEY && nValue <= MAX_MONEY); }

/** The legacy default fee that was defined in ZIP 313. */
static const CAmount LEGACY_DEFAULT_FEE = 1000;

/** Type-safe wrapper class to for fee rates
 * (how much to pay based on transaction size)
 */
class CFeeRate
{
private:
    CAmount nSatoshisPerK; // unit is zatoshis-per-1,000-bytes
public:
    CFeeRate() : nSatoshisPerK(0) { }
    explicit CFeeRate(const CAmount& _nSatoshisPerK): nSatoshisPerK(_nSatoshisPerK) { }
    CFeeRate(const CAmount& nFeePaid, size_t nSize);
    CFeeRate(const CFeeRate& other) { nSatoshisPerK = other.nSatoshisPerK; }

    CAmount GetFeeForRelay(size_t size) const; // unit returned is zatoshis
    CAmount GetFee(size_t size) const; // unit returned is zatoshis
    CAmount GetFeePerK() const { return GetFee(1000); } // zatoshis-per-1000-bytes

    friend bool operator<(const CFeeRate& a, const CFeeRate& b) { return a.nSatoshisPerK < b.nSatoshisPerK; }
    friend bool operator>(const CFeeRate& a, const CFeeRate& b) { return a.nSatoshisPerK > b.nSatoshisPerK; }
    friend bool operator==(const CFeeRate& a, const CFeeRate& b) { return a.nSatoshisPerK == b.nSatoshisPerK; }
    friend bool operator<=(const CFeeRate& a, const CFeeRate& b) { return a.nSatoshisPerK <= b.nSatoshisPerK; }
    friend bool operator>=(const CFeeRate& a, const CFeeRate& b) { return a.nSatoshisPerK >= b.nSatoshisPerK; }
    CFeeRate& operator+=(const CFeeRate& a) { nSatoshisPerK += a.nSatoshisPerK; return *this; }
    std::string ToString() const;

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nSatoshisPerK);
    }
};

#endif //  BITCOIN_AMOUNT_H
