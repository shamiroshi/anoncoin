# Anoncoin (ANON)

Anoncoin is a proof-of-work cryptocurrency with shielded transactions, forked from
[zcashd 6.20.0](https://github.com/zcash/zcash) at commit
[`558f686`](https://github.com/zcash/zcash/commit/558f686599586f55def3db86955d74d3be44605e).
This repository is the full node, the wallet and the miner — one program, no other components.

The full history of upstream zcashd is preserved below the Anoncoin commits, so every change this
fork makes can be read with `git diff 558f686..main` and audited line by line.

Mainnet is live. It is also very early: there is currently one miner, so blocks arrive far slower
than the 75-second target, and the only published binary is Linux x86-64. Treat it accordingly.

- Website and block explorer: <https://anoncoin.netlify.app>
- Mainnet genesis: `07c2bff14d7b39b18fb9cedd6dc278505f8e29fac01a0e56a2e0bf8b1fbfc976`

## Consensus at a glance

| | |
|---|---|
| Proof of work | Equihash (144,5) |
| Block target | 75 seconds |
| Network upgrades | Every upgrade through NU6.2 is active from genesis |
| Shielded pools | Sprout, Sapling, Orchard — all available at block 0 |
| Block subsidy | 250,000 ANON, halving every 84,000 blocks, five times |
| Tail emission | 10,000 ANON per block for ever from block 420,000 |
| Premine | 1,000,000,000 ANON in block 1, enforced by consensus |
| Dev fund / founders reward | None. The miner takes 100% of every subsidy |
| Mainnet P2P port | 9233 (testnet 19233) |
| Transparent address prefixes | `a1` / `a3` mainnet, `am` / `a2` testnet |

### Emission

There is no slow start — block 1 pays its full subsidy. The curve is front-loaded, halving five
times across roughly the first year (84,000 blocks is about 72.9 days at 75 seconds), and then
flat for ever:

| Height | Reward per block |
|---|---|
| 0 – 83,999 | 250,000 ANON |
| 84,000 – 167,999 | 125,000 ANON |
| 168,000 – 251,999 | 62,500 ANON |
| 252,000 – 335,999 | 31,250 ANON |
| 336,000 – 419,999 | 15,625 ANON |
| 420,000 and after | 10,000 ANON, permanently |

Because the tail never decays there is no maximum supply. `MAX_MONEY` is 90e9 ANON, which is not a
monetary cap but a representability limit: the chain counts supply in signed 64-bit zatoshi, whose
ceiling is about 92.23e9 ANON. Year one issues roughly 41.69e9 and the tail adds about 4.2e9 a
year, so the ceiling arrives roughly 11.5 years after launch and the network will need a hard fork
before then. This is the single most important thing to know before building on it.

### Premine

Block 1 pays **1,000,000,000 ANON** to `a1WTSvK6kjco92Hvm1E2VuGzQkFx3iAD4oS`, on top of that
block's ordinary 250,000 subsidy. It is checked in `ContextualCheckBlock` the same way Zcash
enforced its founders reward, so a miner cannot skip it or redirect it to themselves.

librustzcash refuses to deserialize a single transparent output above 21,000,000 ANON, so the
premine is paid as 50 outputs of 20,000,000 in the same coinbase; consensus checks the total paid
to the premine script, not the shape of the split. The address is cross-checked against its
scriptPubKey at startup, so editing one without the other aborts the node rather than quietly
paying somewhere else.

See `src/consensus/params.h` for all of the above as actual constants.

### Changes to upstream consensus worth knowing

- **Minimum difficulty is much lower than Zcash's.** `powLimit` on mainnet is
  `07ffffff…` rather than `0007ffff…`. At Zcash's limit a minimum-difficulty Equihash (144,5)
  block costs roughly 8,192 solutions, which is around 19 CPU-core-hours — unmineable for a chain
  starting from zero hashrate. The floor here is about 32 solutions. Difficulty rises normally as
  hashrate joins.
- **Genesis is exempt from `CheckBlockBodyAuthCommitment`**, which would otherwise ask for the
  upgrade epoch at height −1, since every upgrade is active from height 0.
- **The genesis block index carries the empty Sapling and Orchard roots**, which `ConnectBlock`
  requires of block 1's parent under NU5.
- **`-minewithoutpeers`** (default off) lets the first node on a new chain mine without waiting
  for peers or for initial block download to finish.

## Joining the network

> **There are no DNS seeds yet.** A node with no `addnode` line has nowhere to connect and will
> sit at height 0 for ever. This is the single most common way to get stuck.

Put this in your `zcash.conf`:

```ini
addnode=104.168.79.93:9233
```

A minimal working config:

```ini
rpcuser=anon
rpcpassword=PUT-A-LONG-RANDOM-STRING-HERE
addnode=104.168.79.93:9233
```

The node will not start at all without an RPC password. Generate one rather than inventing it:

```sh
printf 'rpcuser=anon\nrpcpassword=%s\naddnode=104.168.79.93:9233\n' \
  "$(head -c 32 /dev/urandom | base64)" > ~/.zcash/zcash.conf
```

Then:

```sh
./src/zcashd -daemon
./src/zcash-cli getblockchaininfo
```

Note that the executables, the data directory and the config file still carry their upstream
names: the node is `zcashd`, it stores data in `~/.zcash` and reads `zcash.conf`. It runs Anoncoin
consensus rules regardless of what the files are called.

## Building from source

Works on Linux and macOS, and on Windows through WSL2. The build is hermetic — `zcutil/build.sh`
compiles Boost, BerkeleyDB, libsodium, the Rust crates and everything else into `depends/` before
touching the node, so nothing comes from system libraries.

Build-tool prerequisites on Debian or Ubuntu (these are tools only; the libraries are built by the
tree, and the Rust toolchain is downloaded and pinned by the build, so do not install one
yourself):

```sh
sudo apt-get update
sudo apt-get install -y \
  build-essential pkg-config libc6-dev m4 g++-multilib \
  autoconf libtool ncurses-dev unzip git python3 python3-zmq \
  zlib1g-dev curl bsdmainutils automake cmake ca-certificates \
  libssl-dev
```

Then:

```sh
git clone https://github.com/CondomFun/anoncoin.git
cd anoncoin
./zcutil/build.sh -j$(nproc)
./src/zcashd --version
```

Budget 8 GB of RAM or add swap — linking is the memory peak, and a 4 GB machine needs `-j3` or
lower to get through it. Source plus build artifacts need roughly 15 GB of disk. The first build
takes one to three hours; later ones take minutes.

You do **not** need to fetch proving parameters. The Sapling and Orchard parameters are compiled
into the binary and `zcutil/fetch-params.sh` downloads nothing, whatever older Zcash guides say.

Three executables land in `src/`: `zcashd` (node, wallet and miner), `zcash-cli` (the JSON-RPC
client) and `zcash-tx` (offline transaction construction).

## Mining

The node mines on its own CPU; there is no separate miner and no pool yet.

```ini
gen=1
genproclimit=1
```

Each tromp (144,5) solver instance needs about 2.5 GB of RAM, so size `genproclimit` by memory
rather than by core count — oversubscribing sends the machine into swap and costs far more
throughput than it gains.

## Platform support

| Platform | Status |
|---|---|
| Linux x86-64 | Supported; prebuilt binaries and source builds both tested |
| macOS | Source only, untested on this fork |
| Windows | No native build; use WSL2 |
| ARM64 | Untested, and mining needs ~2.5 GB per solver instance |

The published binaries are compiled on the project's own machine and are not reproducible, so
running them means trusting that machine. Building from source is how you avoid that, and anyone
running meaningful value should.

## License

Anoncoin is free software released under the MIT license, as zcashd is. See [`COPYING`](COPYING)
for the full text and the Autoconf macro exception, and `contrib/debian/copyright` for the
licensing of bundled dependencies.

This is an independent project. It is not affiliated with, endorsed by, or connected to the Zcash
project or the Electric Coin Company.
