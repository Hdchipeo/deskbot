# Nemo Foley & Audio Library — Provenance & Licensing

## Policy (P5-C Updated)
- All Foley effects, character synth accents, and ambience beds are **original Nemo procedural creations** (`original_nemo_synth` / `original_nemo_foley`, deterministic NumPy DSP seeds in `p5b_foley.py` + `p5c_foley.py`).
- **Zero ripped audio:** No samples, voice lines, chimes, or effects from LivingAI EMO, commercial robots, games, films, or copyrighted music tracks.
- **Master vs Runtime:** Lossless WAV PCM `48 kHz / 24-bit` (`5–30 ms` edge fades, DC `< 1e-4`, peak `≤ -1.0 dBFS`). Runtime exports: `24 kHz mono` `.ogg` Opus for `DeskbotSdAudioStreamer`.
- **P5-C Status:** `58` clips synthesized (`status: "authored"`); remaining catalog clips stay `planned` for P5-D/E.

## Authored Master Checksums (Variation 01)
| Clip ID | Bus | Vars | Duration (ms) | Peak (dBFS) | Master SHA256 |
| --- | --- | ---: | ---: | ---: | --- |
| `amb_breeze_soft` | `ambience` | `1` | `4000.0` | `-6.0` | `7de26bd321af8c5e62e0a85e90786662ee4003d8598c501d4edfab34aaa0f05f` |
| `amb_morning_room` | `ambience` | `1` | `4500.0` | `-6.0` | `bed113bfc2a4f7f569febeb5766ea9def52fafdccf9da9e3b7673d0ae6cb1501` |
| `amb_night_quiet` | `ambience` | `1` | `5500.0` | `-6.0` | `d49e7854a340ebbd82d1109cee8d9752d2f5ddfbed1a9792ff17c5e1e11fda9c` |
| `amb_rain_soft` | `ambience` | `1` | `4200.0` | `-5.5` | `ecb3e6332629001927cb6913a44adb65f4c1213dbbf23a6b8c2c1e3ba7b75bd4` |
| `fx_alarm_ring` | `foley` | `2` | `650.0` | `-3.5` | `078e099fad02ee68b796089ab97a7b449d29f4274bf2aa56534fb4d031870600` |
| `fx_bell_ring` | `foley` | `2` | `480.0` | `-3.5` | `e16b23f7e0157a60f8a872203a3cee173d3ea5fcde285089115932242de2e768` |
| `fx_box_squeeze` | `foley` | `2` | `280.0` | `-4.5` | `f96c7b30213084e36600498a0a67311153694f55f1420412726cf5e600a77b45` |
| `fx_brush_stroke` | `foley` | `4` | `380.0` | `-4.5` | `8c276c5caaf3b0f741afbd4cf22d7afe99513428c897d2777611da5b46067813` |
| `fx_bug_flee` | `foley` | `2` | `380.0` | `-4.5` | `de12abfb5c1d49103168f1e2c896d37e688bde7c830700d150f78356c3d3fc87` |
| `fx_bug_skitter` | `foley` | `3` | `460.0` | `-4.0` | `8472867437e666a25cea4f9198241f0beeafb8371295830ae5ea8aafcca2df88` |
| `fx_ceramic_lift` | `foley` | `2` | `260.0` | `-4.0` | `c6c163815caf1072b0aa3619e10883bdb4882ba4d8e0c10ad5fd119198c14ee5` |
| `fx_ceramic_set` | `foley` | `2` | `220.0` | `-3.0` | `df58903427e259e4e4edf5721d6f7003d75b9a9d930d00d651edf6a254d18280` |
| `fx_clock_tick` | `foley` | `2` | `80.0` | `-4.5` | `59ebabb1eddd908b561fb707e109ef244833928619d6f9fbf4af32cc7b34660b` |
| `fx_connector_click` | `foley` | `2` | `130.0` | `-3.5` | `96551f9409fc2e13fa1966e35680061e07148b39e89f33d7779ffd1bc798c3db` |
| `fx_crisp_bite` | `foley` | `3` | `240.0` | `-3.5` | `e40d79b5c96167cdc61d87b622d9a8f23f6e6ef1d8f95098bc30ac91e3066292` |
| `fx_easel_turn` | `foley` | `1` | `450.0` | `-4.5` | `9a0cf77715f4c9ea8fef7910bd6823050141577c7e9eef5ad468b5558e44ebc1` |
| `fx_fabric_swish` | `foley` | `3` | `420.0` | `-5.0` | `09693f7c33367f05325509ea629f0df57e1a0cdef29ec396715e74749275d357` |
| `fx_gear_ratchet` | `foley` | `2` | `320.0` | `-4.0` | `a078ee6e90f141df0efdf97f105960a0af2d506d2092ede759a45f255cc95b69` |
| `fx_glass_lift` | `foley` | `2` | `240.0` | `-4.0` | `70dc7a2d4ffb5e4ec74c461c310eefcb86201f9d13e65ff47cc09dae219e877f` |
| `fx_glass_set` | `foley` | `2` | `240.0` | `-3.0` | `5a466f72092e16abaf24fe954eb52a66d49126329e5972b3bf74912b03a11603` |
| `fx_gulp` | `foley` | `2` | `320.0` | `-3.0` | `031ae9902c6ebafc4319b28e5d3e36b0f9e8d28d93f539827f21594811adc89b` |
| `fx_ice_clink` | `foley` | `2` | `180.0` | `-4.0` | `01dabb10b0de979fd6613721e7b193ada1ddbe5ce9c707c14abd5a19bbf8e5c2` |
| `fx_key_enter` | `foley` | `2` | `160.0` | `-2.5` | `835f8e2daf8df5576473b751a26d6473d299c2761e958a4100024672037ea5c3` |
| `fx_keys_01` | `foley` | `4` | `110.0` | `-4.0` | `0ff374f2905639cb5ce6cf0a250661f983a3dec97bb1760ead87bc36e6b52b9c` |
| `fx_laptop_close` | `foley` | `1` | `280.0` | `-3.0` | `9fc2b73b2df2c42a5338c33e4e91a7a22a28d28bdd0e1b86dbd362de62884f6b` |
| `fx_laptop_open` | `foley` | `1` | `380.0` | `-3.5` | `9264bf08e7be38d11bdeaab1e541b2cd92279bdb7d73a4517f2ac8d3cd7d2db6` |
| `fx_latch_open` | `foley` | `2` | `220.0` | `-3.5` | `59b8d2b1ab5454b24ac32ad2f1a21a5420ba5d093d0b6a17343afbcd45c76d95` |
| `fx_metal_tick` | `foley` | `2` | `140.0` | `-4.0` | `b69e4fb87780777a857c6e444a76a81913252831ec6421fd85f4f4e7cdbb7e6d` |
| `fx_mouse_click` | `foley` | `2` | `90.0` | `-4.0` | `9033d0e87e0136deeac22171ab69a02aaeee9a139b70c18be67194fdbd81a26e` |
| `fx_nemo_blink_tick` | `character_sfx` | `2` | `60.0` | `-6.0` | `01247ec813595cfc00c671d5084b94c6481e41f3fa479aaaaed6b6690d3919ff` |
| `fx_nemo_curious` | `character_sfx` | `2` | `240.0` | `-3.5` | `aeb77a5534e4487c8801605c9e45054037aaf2a0b441907c1f54260f9fb90ffa` |
| `fx_nemo_effort` | `character_sfx` | `2` | `320.0` | `-3.5` | `90fa49e9c052b7d10b59dc5ca80c8efabe2cd3ea10ebf78ddf07e3a883f4890d` |
| `fx_nemo_happy` | `character_sfx` | `3` | `340.0` | `-3.5` | `8381ade28bbe16aa8270bf12164d49bbea9fd4f85310a18ac72a470a6808900d` |
| `fx_nemo_heartbeat` | `character_sfx` | `1` | `480.0` | `-4.0` | `4d733c2888b8557b723b98e66e6c4b8c634520bf39faed9626565c1a774fc1d2` |
| `fx_nemo_idea` | `character_sfx` | `1` | `320.0` | `-3.5` | `2fdefa3d196eed197b23d1124505817362b5fc6b592bbaeb1961c98c8d1adb91` |
| `fx_nemo_orbit` | `character_sfx` | `1` | `520.0` | `-5.0` | `7f0b9db2f8f4062ec0562ae8187db481925a9da807d8aa001494334c54e3b7d5` |
| `fx_nemo_pip` | `character_sfx` | `3` | `120.0` | `-4.0` | `3851ef2e7512426b497478c8fcf80963bcdc511b7451d859134ba64d12a99b96` |
| `fx_nemo_sparkle` | `character_sfx` | `3` | `260.0` | `-4.5` | `09549ffb6c6af5820f7476d46d43e894aaeffcbbb7816b28ccaf4340a453a712` |
| `fx_nemo_success` | `character_sfx` | `2` | `420.0` | `-3.0` | `95ec76e3500bd8f80eec4d177a6233e3268579b2d5c2d88f9ef0ea31c37ed0a8` |
| `fx_nemo_surprise` | `character_sfx` | `2` | `190.0` | `-3.5` | `5442b33e42f7a3e10adf785b15ee5d7e53faa3acb8205395720501adf9ed3967` |
| `fx_nemo_wink` | `character_sfx` | `2` | `140.0` | `-4.0` | `deef76bf10c91ab434ef23bb87f71c4f44ce6585aa731fc0605e948ebb5eb61d` |
| `fx_nemo_yawn` | `character_sfx` | `2` | `780.0` | `-4.5` | `e5a5a5bb327038af76f481981726ce1745b91d98990b2717a9304fc22bddb53c` |
| `fx_noodle_slurp` | `foley` | `2` | `480.0` | `-4.5` | `59e49eac41f8492af7b6b04124c6f6acf373005e8ae9fa29229bc6610d06f0fa` |
| `fx_page_flip` | `foley` | `3` | `280.0` | `-4.5` | `024a4eea3a5039d2ccb081259f41d3b6bb4f87d47731d5de29a62cf2f5fbdb34` |
| `fx_palette_dab` | `foley` | `2` | `180.0` | `-5.0` | `baa3f849ca57a14b6f35959604f67699605edfb1417e86a51eec67719c017fc0` |
| `fx_pencil_scratch` | `foley` | `3` | `340.0` | `-5.0` | `5cbd56f03fb1ab5bb2018d649d4c5db45b146869e3f403f3222830498282c4cd` |
| `fx_pillow_thump` | `foley` | `2` | `340.0` | `-4.5` | `a234b485ab5d6ac6d318604d3835eb8507dea3ddb57697eef04f494605c3b434` |
| `fx_rain_patter` | `foley` | `2` | `600.0` | `-4.0` | `efb5fa3542bc8cfe8c1240c215744500878b41814ba6460eaf89b47938edf53d` |
| `fx_sand_trickle` | `foley` | `1` | `800.0` | `-6.0` | `f0c7fe6a811c789f83dc58b5941bbb7cca6326849d0e7e5cde950abfd8a0c285` |
| `fx_sip` | `foley` | `3` | `340.0` | `-4.5` | `345572263a1d76dcec86b2aad0928e9bd0a237af6aca968692f34832f616673e` |
| `fx_soft_bite` | `foley` | `2` | `260.0` | `-4.5` | `ece2a1d82456da8e5eb0523ff636c3256230f7461494eab46348909a3747e597` |
| `fx_steam_puff` | `foley` | `2` | `420.0` | `-6.0` | `389c097e9aa88440e11d6393004a0601ad141713cc8f403b315e8522ffeb1edf` |
| `fx_straw_sip` | `foley` | `2` | `360.0` | `-4.5` | `f6de50ce1b20528ad7805dc3b79a899964220d2d876e0bec12f55d9865307fc8` |
| `fx_thunder_tiny` | `foley` | `1` | `750.0` | `-4.5` | `e6c3cf4df77482ea4a35784efb8f3d101ffb048b11a7379c4d99e4d8a1920c3d` |
| `fx_water_slosh` | `foley` | `2` | `360.0` | `-4.0` | `f5d3f4a9b3004fa3b097d685629677deb923808686efd94a99e598e8ff88a49f` |
| `fx_weight_grip` | `foley` | `2` | `190.0` | `-3.5` | `b6c63d47fbce238a51385cb6845c7d9556a07bc9d90e3b63465ba049a9f0a4e3` |
| `fx_weight_thump` | `foley` | `2` | `290.0` | `-2.5` | `610589c1fd0072adc8ff26c622bcfee7864a42fd703c33e05f5e9725fada0721` |
| `fx_whoosh_soft` | `foley` | `3` | `280.0` | `-5.5` | `79bd747b1a3e45740682e6e95863b971a17ac8d6d50c206469c57e2f37e9fbe2` |
