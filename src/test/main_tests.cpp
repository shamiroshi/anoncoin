// Copyright (c) 2014 The Bitcoin Core developers
// Copyright (c) 2016-2023 The Zcash developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or https://www.opensource.org/licenses/mit-license.php .

#include "chainparams.h"
#include "main.h"

#include "test/test_bitcoin.h"

#include <algorithm>

#include <boost/signals2/signal.hpp>
#include <boost/test/unit_test.hpp>


BOOST_FIXTURE_TEST_SUITE(main_tests, TestingSetup)

/** Epoch 1's reward. There is no slow start, so block 1 already pays this. */
const CAmount INITIAL_SUBSIDY = 250000 * COIN;

/**
 * The emission curve, pinned height by height. The boundary pairs (83,999 vs
 * 84,000 and so on) are the point of this table: an off-by-one in the epoch
 * arithmetic is a consensus break.
 */
static const struct { int nHeight; CAmount nRewardCoins; } EMISSION_SCHEDULE[] = {
    {          0,      0 },  // genesis: its coinbase is zero-valued and baked in
    {          1, 250000 },  // epoch 1 starts paying in full immediately
    {      83999, 250000 },
    {      84000, 125000 },  // epoch 2
    {     167999, 125000 },
    {     168000,  62500 },  // epoch 3
    {     251999,  62500 },
    {     252000,  31250 },  // epoch 4
    {     335999,  31250 },
    {     336000,  15625 },  // epoch 5
    {     419999,  15625 },
    {     420000,  10000 },  // the flat tail begins, and never ends
    {     420001,  10000 },
    {    1000000,  10000 },
    {   50000000,  10000 },
    { 2000000000,  10000 },  // still 10,000 near the top of a 32-bit height
};

BOOST_AUTO_TEST_CASE(block_subsidy_test)
{
    // The schedule is a property of Anoncoin rather than of a network, so all
    // three networks must agree on it.
    for (auto network : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET, CBaseChainParams::REGTEST}) {
        const Consensus::Params& consensusParams = Params(network).GetConsensus();
        for (auto entry : EMISSION_SCHEDULE) {
            BOOST_CHECK_EQUAL(consensusParams.GetBlockSubsidy(entry.nHeight), entry.nRewardCoins * COIN);
        }
    }
}

BOOST_AUTO_TEST_CASE(halving_index_test)
{
    const Consensus::Params& consensusParams = Params(CBaseChainParams::MAIN).GetConsensus();

    // Each epoch halves exactly once, and each boundary is sharp.
    for (int epoch = 1; epoch <= Consensus::SUBSIDY_EPOCH_COUNT; epoch++) {
        int firstHeight = (epoch - 1) * Consensus::SUBSIDY_EPOCH_LENGTH;
        int lastHeight = firstHeight + Consensus::SUBSIDY_EPOCH_LENGTH - 1;
        BOOST_CHECK_EQUAL(consensusParams.Halving(std::max(firstHeight, 1)), epoch - 1);
        BOOST_CHECK_EQUAL(consensusParams.Halving(lastHeight), epoch - 1);
        BOOST_CHECK_EQUAL(consensusParams.HalvingHeight(lastHeight, epoch), firstHeight + Consensus::SUBSIDY_EPOCH_LENGTH);
    }

    // The index saturates: there is no sixth halving, ever.
    BOOST_CHECK_EQUAL(consensusParams.Halving(Consensus::SUBSIDY_TAIL_HEIGHT), Consensus::SUBSIDY_EPOCH_COUNT);
    BOOST_CHECK_EQUAL(consensusParams.Halving(50000000), Consensus::SUBSIDY_EPOCH_COUNT);
    BOOST_CHECK_EQUAL(consensusParams.Halving(0), 0);
}

BOOST_AUTO_TEST_CASE(premine_test)
{
    for (auto network : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET, CBaseChainParams::REGTEST}) {
        const CChainParams& params = Params(network);
        const Consensus::Params& consensusParams = params.GetConsensus();

        // The premine is payable at exactly one height, and nowhere else.
        BOOST_CHECK_EQUAL(consensusParams.GetPremineAmount(0), 0);
        BOOST_CHECK_EQUAL(consensusParams.GetPremineAmount(1), Consensus::PREMINE_AMOUNT);
        BOOST_CHECK_EQUAL(consensusParams.GetPremineAmount(2), 0);
        BOOST_CHECK_EQUAL(consensusParams.GetPremineAmount(Consensus::SUBSIDY_TAIL_HEIGHT), 0);

        // Block 1 therefore spends 1,000,250,000 ANON in total.
        BOOST_CHECK_EQUAL(
            consensusParams.GetBlockSubsidy(1) + consensusParams.GetPremineAmount(1),
            1000250000LL * COIN);

        // The destination decodes, and is the same script on every network.
        BOOST_CHECK(!params.GetPremineScript().empty());
        BOOST_CHECK(params.GetPremineScript() == Params(CBaseChainParams::MAIN).GetPremineScript());
    }

    // Each output of the split must be deserializable by librustzcash.
    BOOST_CHECK(Consensus::PREMINE_OUTPUT_AMOUNT <= Consensus::MAX_TRANSPARENT_OUTPUT);
    BOOST_CHECK_EQUAL(
        Consensus::PREMINE_OUTPUT_AMOUNT * Consensus::PREMINE_OUTPUT_COUNT,
        Consensus::PREMINE_AMOUNT);
}

BOOST_AUTO_TEST_CASE(subsidy_limit_test)
{
    const Consensus::Params& consensusParams = Params(CBaseChainParams::MAIN).GetConsensus();

    // Sum the whole decaying part of the curve: heights 0 through 419,999.
    CAmount nSum = 0;
    for (int nHeight = 0; nHeight < Consensus::SUBSIDY_TAIL_HEIGHT; nHeight++) {
        CAmount nSubsidy = consensusParams.GetBlockSubsidy(nHeight);
        BOOST_CHECK(nSubsidy <= INITIAL_SUBSIDY);
        nSum += nSubsidy;
        BOOST_CHECK(MoneyRange(nSum));
    }

    // 84,000 * (250,000 + 125,000 + 62,500 + 31,250 + 15,625), less the
    // 250,000 that height 0 does not pay.
    BOOST_CHECK_EQUAL(nSum, 40687250000LL * COIN);

    // Year one, including the premine.
    const CAmount yearOne = nSum + consensusParams.GetPremineAmount(Consensus::PREMINE_HEIGHT);
    BOOST_CHECK_EQUAL(yearOne, 41687250000LL * COIN);
    BOOST_CHECK(MoneyRange(yearOne));

    // The tail is perpetual, so there is no convergent total supply: MAX_MONEY
    // is a representability limit and the chain will reach it. Pin how long
    // that takes, because it is the deadline for a hard fork.
    const int64_t blocksPerYear = (365LL * 24 * 60 * 60) / Consensus::POST_BLOSSOM_POW_TARGET_SPACING;
    const CAmount tailPerYear = Consensus::TAIL_BLOCK_SUBSIDY * blocksPerYear;
    const int64_t yearsOfHeadroom = (MAX_MONEY - yearOne) / tailPerYear;
    BOOST_CHECK_EQUAL(yearsOfHeadroom, 11);
}

bool ReturnFalse() { return false; }
bool ReturnTrue() { return true; }

BOOST_AUTO_TEST_CASE(test_combiner_all)
{
    boost::signals2::signal<bool (), CombinerAll> Test;
    BOOST_CHECK(Test());
    Test.connect(&ReturnFalse);
    BOOST_CHECK(!Test());
    Test.connect(&ReturnTrue);
    BOOST_CHECK(!Test());
    Test.disconnect(&ReturnFalse);
    BOOST_CHECK(Test());
    Test.disconnect(&ReturnTrue);
    BOOST_CHECK(Test());
}
BOOST_AUTO_TEST_SUITE_END()
