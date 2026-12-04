#include <gtest/gtest.h>

#include "main.h"
#include "util/moneystr.h"
#include "chainparams.h"
#include "consensus/funding.h"
#include "fs.h"
#include "key_io.h"
#include "util/strencodings.h"
#include "zcash/Address.hpp"
#include "wallet/wallet.h"
#include "amount.h"
#include <memory>
#include <string>
#include <set>
#include <vector>
#include "util/system.h"
#include "util/test.h"

// To run tests:
// ./zcash-gtest --gtest_filter="DevFundTest.*"

//
// Anoncoin pays the whole block subsidy to the miner. Zcash's founders reward,
// its ZIP 214 funding streams, the NU6 deferred lockbox and the ZIP 271
// disbursements are all switched off, so the tests here assert that the
// machinery stays off rather than exercising distributions that no longer
// exist. The one mandatory non-miner payment is the premine at height 1, and
// that is covered by main_tests.cpp (amounts) and test_checkblock.cpp
// (consensus enforcement).
//

TEST(DevFundTest, NoFoundersReward) {
    for (auto network : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET, CBaseChainParams::REGTEST}) {
        SelectParams(network);
        const CChainParams& params = Params();

        // GetLastFoundersRewardBlockHeight returning 0 is what makes every
        // "nHeight <= GetLastFoundersRewardBlockHeight(nHeight)" guard in the
        // node false, so no coinbase is ever asked for a founders output.
        EXPECT_EQ(0, params.GetConsensus().GetLastFoundersRewardBlockHeight(0));
        EXPECT_EQ(0, params.GetConsensus().GetLastFoundersRewardBlockHeight(1));
        EXPECT_EQ(0, params.GetConsensus().GetLastFoundersRewardBlockHeight(Consensus::SUBSIDY_TAIL_HEIGHT));

        // And there is no address list to pay one to.
        EXPECT_THROW(params.GetFoundersRewardAddressAtHeight(1), std::runtime_error);
    }
}

TEST(DevFundTest, NoFundingStreams) {
    for (auto network : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET}) {
        SelectParams(network);
        const Consensus::Params& consensus = Params().GetConsensus();

        // Canopy is active from genesis on both of these networks, so an
        // active stream would be found here if any were configured.
        for (int nHeight : {1, 1000, Consensus::SUBSIDY_TAIL_HEIGHT, 50000000}) {
            EXPECT_TRUE(consensus.GetActiveFundingStreams(nHeight).empty());
            EXPECT_TRUE(consensus.GetActiveFundingStreamElements(nHeight).empty());
            EXPECT_TRUE(consensus.GetLockboxDisbursementsForHeight(nHeight).empty());
        }

        for (uint32_t idx = Consensus::FIRST_FUNDING_STREAM; idx < Consensus::MAX_FUNDING_STREAMS; idx++) {
            EXPECT_FALSE(consensus.vFundingStreams[idx].has_value());
        }
    }
}

// The whole subsidy reaches the miner: nothing is skimmed at any height on the
// curve, including the first block, an epoch boundary and the perpetual tail.
TEST(DevFundTest, WholeSubsidyGoesToTheMiner) {
    SelectParams(CBaseChainParams::MAIN);
    const Consensus::Params& consensus = Params().GetConsensus();

    for (int nHeight : {1, 83999, 84000, Consensus::SUBSIDY_TAIL_HEIGHT, 50000000}) {
        CAmount blockSubsidy = consensus.GetBlockSubsidy(nHeight);
        EXPECT_GT(blockSubsidy, 0);

        CAmount diverted = 0;
        for (const Consensus::FundingStreamElement& elem : consensus.GetActiveFundingStreamElements(nHeight, blockSubsidy)) {
            diverted += elem.second;
        }
        EXPECT_EQ(0, diverted);
    }
}

// A funding stream cannot be configured before Canopy, which is the guard that
// keeps the retired ZIP 214 slots from being revived by accident.
TEST(DevFundTest, FundingStreamRejectedBeforeCanopy) {
    auto consensus = RegtestActivateCanopy(false, 200);

    KeyIO keyIO(Params());
    auto sk = libzcash::SaplingSpendingKey(uint256());
    auto shieldedAddr = keyIO.EncodePaymentAddress(sk.default_address());
    ASSERT_THROW(
        Consensus::FundingStream::ParseFundingStream(
            consensus,
            Params(),
            1,
            100,
            {
                "t2UNzUUx8mWBCRYPRezvA363EYXyEpHokyi",
                shieldedAddr,
            },
            false
        ),
        std::runtime_error
    );

    RegtestDeactivateCanopy();
}
