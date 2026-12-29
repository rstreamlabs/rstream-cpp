# Changelog

## [1.17.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.16.1...1.17.0) (2026-12-29)


### Features

* **webtty:** negotiate hybrid key exchange and authenticate endpoint identities ([#85](https://github.com/rstreamlabs/rstream-cpp/issues/85)) ([a12d8ca](https://github.com/rstreamlabs/rstream-cpp/commit/a12d8ca3d3278a2f4cd892bddd1419d3a4ce3ce1))


### Bug Fixes

* **webtty:** report incompatible crypto suites during negotiation ([2fe577d](https://github.com/rstreamlabs/rstream-cpp/commit/2fe577d0e48a316356b39ebd0e8f44459a3b900f))
* **webtty:** report incompatible crypto suites during negotiation ([#87](https://github.com/rstreamlabs/rstream-cpp/issues/87)) ([5e4cc90](https://github.com/rstreamlabs/rstream-cpp/commit/5e4cc90dcce0b24badd7c3ce0fc926e582a99203))

## [1.16.1](https://github.com/rstreamlabs/rstream-cpp/compare/1.16.0...1.16.1) (2026-12-13)


Version 1.16.0 was not published. Use 1.16.1 to list and watch clients and tunnels and to obtain TURN credentials.

### Bug Fixes

* pass executors directly to Asio strand creation ([cc87ef6](https://github.com/rstreamlabs/rstream-cpp/commit/cc87ef67f785e0548de9d79f3cd95307a2773af2))

## [1.16.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.15.3...1.16.0) (2026-12-12)


### Features

* watch Engine inventory and obtain TURN credentials in native clients ([#80](https://github.com/rstreamlabs/rstream-cpp/issues/80)) ([2e18bdb](https://github.com/rstreamlabs/rstream-cpp/commit/2e18bdb21ad05535927b2799b080470259077fc6))


### Bug Fixes

* read the TURN allocation hint from the signed PAT header ([25bc07f](https://github.com/rstreamlabs/rstream-cpp/commit/25bc07fc00c122346af3737fd153afb03fd4421b))
* **tls:** recognize transport EOF across plugin DLLs ([f71e5d8](https://github.com/rstreamlabs/rstream-cpp/commit/f71e5d81cf125e0a4bbc628c84406ad663f2cbc1))
* **tunnel:** drain both stream directions after a clean FIN ([a2a84f8](https://github.com/rstreamlabs/rstream-cpp/commit/a2a84f8d0e570ef92c16841d1d5204102c831368))
* **tunnel:** preserve the response after a TCP half-close ([d6f40ba](https://github.com/rstreamlabs/rstream-cpp/commit/d6f40ba3db9c01159a5b96b00cfbafeac3d2253e))

## [1.15.3](https://github.com/rstreamlabs/rstream-cpp/compare/1.15.2...1.15.3) (2026-11-19)


### Bug Fixes

* build Linux release packages with the retained Yocto SDK ([824ab9b](https://github.com/rstreamlabs/rstream-cpp/commit/824ab9b931d949f1f3a1b07b517321c5670fa8fd))
* **ci:** pin the Linux and Windows release build host ([#73](https://github.com/rstreamlabs/rstream-cpp/issues/73)) ([792fc70](https://github.com/rstreamlabs/rstream-cpp/commit/792fc708db50170103264c90bbf347b8b662d71a))

## [1.15.2](https://github.com/rstreamlabs/rstream-cpp/compare/1.15.1...1.15.2) (2026-11-19)


### Bug Fixes

* **release:** stop when a package upload fails ([#63](https://github.com/rstreamlabs/rstream-cpp/issues/63)) ([449829c](https://github.com/rstreamlabs/rstream-cpp/commit/449829c26d99f4494047d80004c84e4e00e2fafc))

## [1.15.1](https://github.com/rstreamlabs/rstream-cpp/compare/1.15.0...1.15.1) (2026-11-06)


### Bug Fixes

* **cli:** parse HTTP CORS options during tunnel startup ([#60](https://github.com/rstreamlabs/rstream-cpp/issues/60)) ([afefb2d](https://github.com/rstreamlabs/rstream-cpp/commit/afefb2d0df06be58141b4bbdf2bef7ddad016893))

## [1.15.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.14.8...1.15.0) (2026-10-28)


### Features

* **http:** expose tunnel CORS options in SDK and CLI ([#55](https://github.com/rstreamlabs/rstream-cpp/issues/55)) ([061c4fc](https://github.com/rstreamlabs/rstream-cpp/commit/061c4fc1534f8364d2be86409921b0bd49cde6f3))
* **webtty:** add explicit termination with owned process cleanup ([c5721fb](https://github.com/rstreamlabs/rstream-cpp/commit/c5721fbf784c8e96d7235c5387555a16a3e0ff75))
* **webtty:** describe the managed execution identity in Ack ([d282807](https://github.com/rstreamlabs/rstream-cpp/commit/d2828074f34f091b989fb43de7469b389d715d3c))
* **webtty:** support explicit termination with confirmed native results ([9715bd8](https://github.com/rstreamlabs/rstream-cpp/commit/9715bd80605e3fa52a7a07ee1e2dec89b765ff4e))


### Bug Fixes

* **build:** prefer headers matching selected OpenSSL libraries ([a4e05a2](https://github.com/rstreamlabs/rstream-cpp/commit/a4e05a27b720eb2cc65589111200dbc297c3a3f1))
* **webtty:** isolate concurrent process launches and preserve Darwin exits ([54cc84a](https://github.com/rstreamlabs/rstream-cpp/commit/54cc84abac82b9cf70c800b599a4a569505008a9))
* **webtty:** isolate Unix child descriptors across active sessions ([8ef8e0b](https://github.com/rstreamlabs/rstream-cpp/commit/8ef8e0ba56588b2cdf77986dbad778def2f34915))
* **webtty:** preserve results while Darwin descendants finish exiting ([22ffa04](https://github.com/rstreamlabs/rstream-cpp/commit/22ffa045e839512d972820d6a3b15e9c23ab001d))
* **webtty:** retain completion ownership and shutdown error evidence ([6a86048](https://github.com/rstreamlabs/rstream-cpp/commit/6a860481962b5ed2bd1cbc9fd80e1f7a6cc7c0d0))

## [1.14.8](https://github.com/rstreamlabs/rstream-cpp/compare/1.14.7...1.14.8) (2026-10-09)


### Bug Fixes

* **config:** reject external mTLS signers explicitly ([5837e37](https://github.com/rstreamlabs/rstream-cpp/commit/5837e3705aac3a9fbaf54f117f7415cd2d749797))

## [1.14.7](https://github.com/rstreamlabs/rstream-cpp/compare/1.14.6...1.14.7) (2026-09-28)


### Bug Fixes

* **packaging:** serialize runtime plugin copies ([7bff131](https://github.com/rstreamlabs/rstream-cpp/commit/7bff13139d2a84edc78403d7f53792f29a73251b))
* **packaging:** serialize runtime plugin copies ([71ee489](https://github.com/rstreamlabs/rstream-cpp/commit/71ee48964c42de8f03e4ffac36d6e81c5801d22b))
* **webtty:** align interactive shutdown semantics ([fe7011f](https://github.com/rstreamlabs/rstream-cpp/commit/fe7011f707026892d36eca37b2b32a3403069dd9))
* **webtty:** align interactive shutdown semantics ([bfc7798](https://github.com/rstreamlabs/rstream-cpp/commit/bfc77982dc693be04a31356b3b8a55d134c53cc2))

## [1.14.6](https://github.com/rstreamlabs/rstream-cpp/compare/1.14.5...1.14.6) (2026-09-26)


### Bug Fixes

* **packaging:** bundle macOS runtime dependencies ([4c745cb](https://github.com/rstreamlabs/rstream-cpp/commit/4c745cb573b81fbb8525678afabf7cc0ba006615))
* **webtty:** make terminal shutdown lifecycle deterministic ([92f274e](https://github.com/rstreamlabs/rstream-cpp/commit/92f274ed15c65937cbe24f80e55166f3ce0c81f4))
* **webtty:** order session shutdown safely ([c68d435](https://github.com/rstreamlabs/rstream-cpp/commit/c68d43535c2d5caa9e46f575973926e8d418f0f6))
* **webtty:** preserve final frame during plain shutdown ([6494bf8](https://github.com/rstreamlabs/rstream-cpp/commit/6494bf88ceee95f9bdb2707e7fd5e3d7efa09527))

## [1.14.5](https://github.com/rstreamlabs/rstream-cpp/compare/1.14.4...1.14.5) (2026-09-25)


### Bug Fixes

* **webtty:** make child exit tracking concurrent-safe ([61171a9](https://github.com/rstreamlabs/rstream-cpp/commit/61171a9d0cf721c4ad0b0436c6b19ed0dd2652ee))

## [1.14.4](https://github.com/rstreamlabs/rstream-cpp/compare/1.14.3...1.14.4) (2026-09-09)


### Bug Fixes

* **build:** make examples and fixtures portable to Windows ([355ea8e](https://github.com/rstreamlabs/rstream-cpp/commit/355ea8e9319662a70ef509b241bf2ff758bfee59))
* **cpp:** qualify optimized Boost 1.83 consumers on Windows ([909e5a8](https://github.com/rstreamlabs/rstream-cpp/commit/909e5a8ebde0e204650b64fed0a358283120941c))
* **cpp:** stage HTTP example plugins and clarify FIFO completion ownership ([bf72b3e](https://github.com/rstreamlabs/rstream-cpp/commit/bf72b3ebd7d372e440adbb9100fee31c571326fa))
* **examples:** retain HTTP coroutine address arguments ([92910ed](https://github.com/rstreamlabs/rstream-cpp/commit/92910ed2ab41ee90fff57d61d400663975cfd5e1))
* **stun:** qualify attribute type lookup for MSVC ([18faccd](https://github.com/rstreamlabs/rstream-cpp/commit/18faccdfb515194bf34ab8962efb3051096d0d6a))
* **stun:** reject lengths that exceed wire fields ([15b7b1e](https://github.com/rstreamlabs/rstream-cpp/commit/15b7b1ea082217f7f3e17ee00b666630aff9d086))
* **webtty:** discover transports and harden asynchronous and Windows lifecycles ([e823805](https://github.com/rstreamlabs/rstream-cpp/commit/e823805889fc705844fa4877db4bb899e56021a0))
* **webtty:** discover transports and harden asynchronous ownership ([cfc72bd](https://github.com/rstreamlabs/rstream-cpp/commit/cfc72bdd63e0adf3a2fb5cbf553ca43c05b8a640))
* **webtty:** recover missed Darwin FIFO EOF notifications ([09c0d38](https://github.com/rstreamlabs/rstream-cpp/commit/09c0d3818ef3e9af0272461a7a34ac5a84d3cd0a))
* **windows:** complete synchronous I/O cancellation before closing handles ([fa29e14](https://github.com/rstreamlabs/rstream-cpp/commit/fa29e149fbaad0a3e5da4b99255ecc90add0127a))

## [1.14.3](https://github.com/rstreamlabs/rstream-cpp/compare/1.14.2...1.14.3) (2026-08-13)


### Bug Fixes

* **webtty:** serialize remote close with pending writes ([7db0f0a](https://github.com/rstreamlabs/rstream-cpp/commit/7db0f0afc10f5de55437f2bf2e5467c795c393d9))

## [1.14.2](https://github.com/rstreamlabs/rstream-cpp/compare/1.14.1...1.14.2) (2026-08-09)


### Bug Fixes

* **conan:** avoid broken Boost Cobalt packages ([e9ede85](https://github.com/rstreamlabs/rstream-cpp/commit/e9ede854aa375c3167a74b2bcaea699e443f0ed5))
* **conan:** isolate production Boost options ([406b52f](https://github.com/rstreamlabs/rstream-cpp/commit/406b52ffa6ae2715d0320a0d298772c658f505b0))

## [1.14.1](https://github.com/rstreamlabs/rstream-cpp/compare/1.14.0...1.14.1) (2026-08-03)


### Bug Fixes

* **webtty:** align administrative login environment ([f6dac4d](https://github.com/rstreamlabs/rstream-cpp/commit/f6dac4d6705bcb244221052ed5340c2578754eba))
* **webtty:** fail fast on invalid login accounts ([c65dc8d](https://github.com/rstreamlabs/rstream-cpp/commit/c65dc8df4cfa6393c1fd4369a879752e648e0dae))

## [1.14.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.13.0...1.14.0) (2026-08-01)


### Features

* **edge:** release routed endpoints and published TCP options ([3b3dafb](https://github.com/rstreamlabs/rstream-cpp/commit/3b3dafbdd78fbf06c192ffe2808049754cbd5cde))
* **edge:** support routed stream endpoints ([bdf7377](https://github.com/rstreamlabs/rstream-cpp/commit/bdf7377027ef59d3f773bb45ea42dbda706b2597))
* harden C++ SDK runtime and build matrix ([97c8831](https://github.com/rstreamlabs/rstream-cpp/commit/97c8831efbdd6cf58a72070e7495fd4d4a9d80f7))
* **tunnel:** support published TCP options ([cdd5475](https://github.com/rstreamlabs/rstream-cpp/commit/cdd5475e4663eeeec4c4d32a426126d0f6234039))


### Bug Fixes

* **edge:** allow cross-region routing for every protocol ([052b41b](https://github.com/rstreamlabs/rstream-cpp/commit/052b41bc5198efd3d17c06ef57aaf062ab199030))
* finalize C++ SDK hardening ([1c9508c](https://github.com/rstreamlabs/rstream-cpp/commit/1c9508c5309ce2b56b4ff36ec5bedf7fc9b5d688))
* harden asynchronous SDK runtime ([e868ec9](https://github.com/rstreamlabs/rstream-cpp/commit/e868ec9badcedace1d3dc7ddccfc23f75ce1f07d))
* harden dynamic plugin discovery ([9730083](https://github.com/rstreamlabs/rstream-cpp/commit/973008370ad68c57c819671c067427eda97b9057))
* harden metric summary concurrency ([f737b2c](https://github.com/rstreamlabs/rstream-cpp/commit/f737b2cc442bcdd962311879362751c08494a639))
* pass MSVC whole archive as linker flag ([288fba0](https://github.com/rstreamlabs/rstream-cpp/commit/288fba04b932bf6a97a61697b854ba8eb5905c72))
* preserve metrics precision intent on MSVC ([adc804b](https://github.com/rstreamlabs/rstream-cpp/commit/adc804b3f60859dc7170234d04bda3683d4f3f06))
* support shared MSVC packages ([0da48c4](https://github.com/rstreamlabs/rstream-cpp/commit/0da48c4b078245cc8075a5d632bdca4ed1c14bda))
* support strict MSVC builds ([abd450e](https://github.com/rstreamlabs/rstream-cpp/commit/abd450ed8499abb261c8068da6bf57daea548d71))
* support strict Windows package builds ([0d689e5](https://github.com/rstreamlabs/rstream-cpp/commit/0d689e592696fb80f7b3d750a62f07126022feb6))
* use portable function names on MSVC ([366468f](https://github.com/rstreamlabs/rstream-cpp/commit/366468f88a4a489d1737fae722b983e23aee0a56))
* use supported Windows system APIs ([7ca3035](https://github.com/rstreamlabs/rstream-cpp/commit/7ca3035901ecefc12d703c47036a1420226fcd77))

## [1.13.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.12.1...1.13.0) (2026-07-18)


### Features

* add published TCP tunnels ([8eae97f](https://github.com/rstreamlabs/rstream-cpp/commit/8eae97fdef93bd4cb44e904014ce26c36d857e7a))

## [1.12.1](https://github.com/rstreamlabs/rstream-cpp/compare/1.12.0...1.12.1) (2026-07-12)


### Bug Fixes

* close ncat sessions on peer shutdown ([af3c161](https://github.com/rstreamlabs/rstream-cpp/commit/af3c1615e5bec98bb16b386e9b8a01304a14c3d3))

## [1.12.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.11.1...1.12.0) (2026-07-11)


### Features

* add automatic transport and datagram delivery metadata ([d2e9dd5](https://github.com/rstreamlabs/rstream-cpp/commit/d2e9dd5cd3d6466a3e70ff6a3d2bba7948de864a))

## [1.11.1](https://github.com/rstreamlabs/rstream-cpp/compare/1.11.0...1.11.1) (2026-06-24)


### Bug Fixes

* constrain OpenSSL package range ([#27](https://github.com/rstreamlabs/rstream-cpp/issues/27)) ([815a8fa](https://github.com/rstreamlabs/rstream-cpp/commit/815a8faabc23709170802a464d33ec865fced73c))

## [1.11.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.10.0...1.11.0) (2026-06-24)


### Features

* add authenticated WebTTY runtime ([#23](https://github.com/rstreamlabs/rstream-cpp/issues/23)) ([bf64d85](https://github.com/rstreamlabs/rstream-cpp/commit/bf64d85bad09355468f5838f5d1bc5ec9deee71a))

## [1.10.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.9.1...1.10.0) (2026-05-26)


### Features

* advertise WebTTY execution capability labels ([1836fdb](https://github.com/rstreamlabs/rstream-cpp/commit/1836fdbab8495c3dfe041677b48acd392816e48f))

## [1.9.1](https://github.com/rstreamlabs/rstream-cpp/compare/1.9.0...1.9.1) (2026-05-23)


### Bug Fixes

* align runtime credential e2e tests ([de72d8b](https://github.com/rstreamlabs/rstream-cpp/commit/de72d8b504532e7564f2d05e33968ba29caad847))

## [1.9.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.8.1...1.9.0) (2026-05-21)


### Features

* parse proxy TLS configuration ([2eb2190](https://github.com/rstreamlabs/rstream-cpp/commit/2eb2190baa6ddf39de8d908d4e0c7b6fad06946f))

## [1.8.1](https://github.com/rstreamlabs/rstream-cpp/compare/1.8.0...1.8.1) (2026-05-21)


### Bug Fixes

* let Conan consumers skip SDK binaries ([77c3702](https://github.com/rstreamlabs/rstream-cpp/commit/77c3702057f14e30a513c4d03769760c9d932f13))
* make C++ runtime tests release-safe ([e128783](https://github.com/rstreamlabs/rstream-cpp/commit/e1287830f5bfb341f15516383d1677b559ee80c2))

## [1.8.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.7.4...1.8.0) (2026-05-21)


### Features

* support PKCS[#11](https://github.com/rstreamlabs/rstream-cpp/issues/11) credential storage ([c7e141c](https://github.com/rstreamlabs/rstream-cpp/commit/c7e141c09a668e2bea08013d6c9cf0bc3fdf9508))


### Bug Fixes

* export libatomic link dependency portably ([4dad5f9](https://github.com/rstreamlabs/rstream-cpp/commit/4dad5f9edae2fa68e3931a96ed4da541d1a36c2a))
* reject unsupported engine proxy config ([ab0e46c](https://github.com/rstreamlabs/rstream-cpp/commit/ab0e46c99cb718c5645c3d8126eefe409fa76620))

## [1.7.4](https://github.com/rstreamlabs/rstream-cpp/compare/1.7.3...1.7.4) (2026-05-17)


### Bug Fixes

* keep disabled geoip header out of aggregate include ([0e2806d](https://github.com/rstreamlabs/rstream-cpp/commit/0e2806d7f3f55da4fb9cc36cf526f229d49cf6a7))

## [1.7.3](https://github.com/rstreamlabs/rstream-cpp/compare/1.7.2...1.7.3) (2026-05-17)


### Bug Fixes

* retry macos code signing timestamp ([f7baba3](https://github.com/rstreamlabs/rstream-cpp/commit/f7baba36ac3d2cc230c0379e7b05c31add8aaba7))

## [1.7.2](https://github.com/rstreamlabs/rstream-cpp/compare/1.7.1...1.7.2) (2026-05-17)


### Bug Fixes

* publish public conan recipe without channel ([50e0a6b](https://github.com/rstreamlabs/rstream-cpp/commit/50e0a6b57a4aebbc0fab1f49658dee7b89735ba4))

## [1.7.1](https://github.com/rstreamlabs/rstream-cpp/compare/1.7.0...1.7.1) (2026-05-17)


### Bug Fixes

* restore cpp release automation ([3227c5f](https://github.com/rstreamlabs/rstream-cpp/commit/3227c5fc9d49d37ce38339d7b04e1bde598aac47))

## [1.7.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.6.0...1.7.0) (2026-05-13)


### Features

* support mTLS agent authentication ([6f55c5a](https://github.com/rstreamlabs/rstream-cpp/commit/6f55c5a93b22e3afcd8f5809a1e6a6f025e97a01))


### Bug Fixes

* clarify mtls agent authentication limits ([aadcec7](https://github.com/rstreamlabs/rstream-cpp/commit/aadcec719896e09a6f69c3f5d6f03f23439192b7))
* harden cpp sdk tunnel runtime ([8eb1b80](https://github.com/rstreamlabs/rstream-cpp/commit/8eb1b8051a0373ca511a1de43d0b34166f787253))

## [1.6.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.5.1...1.6.0) (2026-04-26)


### Features

* add stable domains and upstream TLS ([3d16d26](https://github.com/rstreamlabs/rstream-cpp/commit/3d16d26b46285c5bb1fb4a08bb6502ed4e4d788e))


### Bug Fixes

* keep generated license metadata C++ safe ([a153db9](https://github.com/rstreamlabs/rstream-cpp/commit/a153db9ae9a34bef3ad19db5fbe84d623813fa44))
* regenerate build metadata on reconfigure ([ead0ecc](https://github.com/rstreamlabs/rstream-cpp/commit/ead0eccfa9a326fe14ee558efd794c9c8a05ff2b))

## [1.5.1](https://github.com/rstreamlabs/rstream-cpp/compare/1.5.0...1.5.1) (2026-03-15)


### Bug Fixes

* fix rstream-rtty-server uri parsing ([0ad5560](https://github.com/rstreamlabs/rstream-cpp/commit/0ad5560c4be3eb18cd38cefde3f5fd2f7bdd9928))

## [1.5.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.4.1...1.5.0) (2026-03-15)


### Features

* add webtty client on windows; add windows arm64 build profile ([2c74242](https://github.com/rstreamlabs/rstream-cpp/commit/2c7424218317edf2773ecfa2a34aeb0e627323e6))

## [1.4.1](https://github.com/rstreamlabs/rstream-cpp/compare/1.4.0...1.4.1) (2026-03-08)


### Bug Fixes

* fix windows builds ([b6dcaa4](https://github.com/rstreamlabs/rstream-cpp/commit/b6dcaa47866ddbed16620f0bd39125a7c8c1a21a))

## [1.4.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.3.1...1.4.0) (2026-02-12)


### Features

* rstrm protocol 1.4 (error codes) ([921c488](https://github.com/rstreamlabs/rstream-cpp/commit/921c48817ab44d1b12ce00b8dce5ac5982ff5f21))

## [1.3.1](https://github.com/rstreamlabs/rstream-cpp/compare/1.3.0...1.3.1) (2026-02-11)


### Bug Fixes

* fix client details / labels ([a8a37d3](https://github.com/rstreamlabs/rstream-cpp/commit/a8a37d3cf57f645367c02abca89324fe0be422e3))

## [1.3.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.2.0...1.3.0) (2026-02-11)


### Features

* add webtty labels for service discovery ([818f133](https://github.com/rstreamlabs/rstream-cpp/commit/818f13330657f51cb4f229f51d29923e56238d1b))

## [1.2.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.1.0...1.2.0) (2026-02-11)


### Features

* add ncat utility ([9ba697a](https://github.com/rstreamlabs/rstream-cpp/commit/9ba697ab0961dc7372f0ffd96c896a88dfe687ba))
* rstrm protocol 1.3, netcat, new config model ([4df2cc1](https://github.com/rstreamlabs/rstream-cpp/commit/4df2cc1f6724ed4331aeaa645b80383dd3808e0a))

## [1.1.0](https://github.com/rstreamlabs/rstream-cpp/compare/1.0.0...1.1.0) (2025-08-27)


### Features

* update rtty protocol, adding error messages ([9ad36ab](https://github.com/rstreamlabs/rstream-cpp/commit/9ad36ab1e7d7c670286e0767be84b58d8c7379f1))
* update rtty protocol, adding error messages ([5e70ffa](https://github.com/rstreamlabs/rstream-cpp/commit/5e70ffaa481bb8eb8871fbe1896a26a9dcc05c63))

## 1.0.0 (2025-05-28)


### ⚠ BREAKING CHANGES

* initial commit

### Features

* initial commit ([51335c2](https://github.com/rstreamlabs/rstream-cpp/commit/51335c209177c3053c748787051f2ca4126f2a05))
