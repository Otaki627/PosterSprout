// =====================================================================================================
//  画面サイズ・端末ごとの設定ファイル
//  （ここの数字を変えるだけで、スマホ・タブレット・パソコンでの見え方や重さを調整できます）
// =====================================================================================================
//
//  ■ 数字の見かた
//    ・「余白」は画面の大きさに対する割合です。0.1 = 画面の 10%。
//    ・「アスペクト比」は 画面の横幅 ÷ 高さ。縦長スマホは 0.46 くらい、パソコンは 1.78 くらい。
//    ・距離は cm（Unreal と同じ単位）、角度は 度、時間は 秒 です。
//
//  ■ 構図（カメラ）の決まりかた
//    1. 画面のアスペクト比に近い「構図プロファイル」を 2 つ選び、その間を なめらかに混ぜます。
//       （たとえば 0.6 の画面なら「縦長スマホ」と「ポスターと同じ形」の中間。急に切り替わりません）
//    2. スマホを横にしたとき（背が低い横長画面）は「スマホ横」の設定が混ざります。
//    3. 地球・床の元の物・床の広さが、余白の内側に入るように、カメラを前後に動かします。
//    4. 地球と元の物が画面の端で切れそうなときは、カメラを少し下げて必ず全部見せます。
//    5. ポスターと同じ形の画面では、Unreal のカメラとまったく同じ構図になります。
//
//  ※ 単位や仕組みを変える必要はありません。数字だけを変えてください。
//  ※ 変えたら、ブラウザを再読み込みすると反映されます。
//    確認用: アドレスの最後に ?debug=1 を付けると、右下に今の設定名や速さ（fps）が出ます。
//            ?tier=high / ?tier=mid / ?tier=low を付けると、端末の性能ランクを試しに固定できます。
// =====================================================================================================

export const LAYOUT = {
  // ---------------------------------------------------------------- 動きのなめらかさ
  easeSeconds: 0.8,        // 画面の形が変わったとき、カメラが新しい構図へ移り変わるのにかける時間（秒）
  settleMs: 160,           // 画面サイズの変化が落ち着くまで待つ時間（ミリ秒）。ウィンドウを引っぱっている間に
                           //   カメラがガタガタしないための待ち時間です。
  maxPullCm: 3000,         // カメラを Unreal の位置から後ろへ下げてよい最大の距離（cm）

  // ---------------------------------------------------------------- 文字の列・ブラウザのバー・歩き回る範囲
  textGap: 0.02,           // 文字の列（'left' / 'side'）の右端と 3D の場面の間のすき間（画面の横幅の割合）。
                           //   文字の列の幅は style.css で決まり、その実際の幅を測って、場面と着地の範囲を
                           //   列の右側に収めます（下の margin.left は「少なくともこれだけ」という最小の余白です）。
  avoidBrowserBar: true,   // true = スマホのブラウザのバー（下のツールバーなど）に隠れる部分を、下の余白に足す
  originalsReach: 1,       // 元の物が歩き回る範囲（Unreal の OriginalWanderRadius = 80cm）の何倍まで、
                           //   画面の端で切れないように見込むか。0 = 見込まない（置いてある場所だけ）

  // ---------------------------------------------------------------- 構図プロファイル（アスペクト比ごと）
  // 各項目の意味:
  //   aspect      … この構図がぴったり使われる画面のアスペクト比（横 ÷ 縦）。'poster' はポスターと同じ形（0.707）。
  //   margin      … 余白。地球や元の物を、画面の上下左右からこれだけ内側に収めます（画面の割合）。
  //   weight      … 構図に入れる強さ（0〜1）。1 = 必ず全部入れる、0.3 = 中心から 3 割の所まで入っていればよい。
  //                   floor = 床の四隅、globe = 地球、originals = 床に置いてある元の物（変身する物も含む）。
  //   center      … 余白の内側の まん中に寄せる強さ（0〜1）。0 = Unreal のカメラの向きのまま、1 = ちょうどまん中、
  //                   0.5 = その半分だけ回す（数字どおりの割合で効きます）。x = 左右、y = 上下。
  //                   カメラの向きを回して寄せます（maxTurn まで）。
  //   lookOffset  … さらに場面をずらす量（画面の割合）。x が + で右へ、y が + で上へ。
  //   closer      … 余裕があるとき、Unreal のカメラ位置より前へ寄ってよい距離（cm）。0 = 寄らない。
  //   fit         … 余白にぴったり収まるようにカメラを前後させる強さ（0〜1）。0 = Unreal の位置のまま、1 = ぴったり。
  //   extraDistance … 計算した位置から、さらに後ろへ下げる距離（cm）。マイナスなら前へ。
  //   fov         … カメラの縦の画角（度）の 下限 min と 上限 max。上限を小さくすると、広角のゆがみが減り、
  //                   代わりにカメラが後ろへ下がります。
  //   maxTurn     … まん中へ寄せるために、カメラの向きを回してよい最大の角度（度）。
  //   edgeGuard   … 地球と元の物を、画面の端からこれだけ内側に「必ず」収める（画面の割合）。0 = この確認をしない。
  //   text        … 文字（タイトル・カード）の並べかた。'top' = 上から縦に、'left' = 左の列、'side' = 左端に細く。
  //   belowText   … true のとき、'top' の文字の下に場面を収めます（なければ false 扱い）。
  profiles: [
    {
      name: 'tall-phone', label: '縦長スマホ',
      aspect: 0.46,
      margin: { top: 0.16, bottom: 0.10, left: 0.035, right: 0.035 },
      weight: { floor: 0.35, globe: 1, originals: 1 },
      center: { x: 1, y: 1 },
      lookOffset: { x: 0, y: 0 },
      closer: 0,
      fit: 1,
      extraDistance: 0,
      fov: { min: 40, max: 62 },
      maxTurn: 12,
      edgeGuard: 0.02,
      text: 'top',
      belowText: true,               // スマホ縦：タイトル・会期などの文字の下に場面を収める（文字と作品が重ならないように）
    },
    {
      name: 'poster', label: 'ポスターと同じ形（タブレット縦など）',
      aspect: 'poster',              // ポスターの形（0.707）。ここは Unreal の構図そのままになるよう、0 にしてあります。
      margin: { top: 0, bottom: 0, left: 0, right: 0 },
      weight: { floor: 0.35, globe: 1, originals: 1 },
      center: { x: 0, y: 0 },
      lookOffset: { x: 0, y: 0 },
      closer: 0,
      fit: 0,                        // ポスターの形では カメラを前後させない（Unreal と同じ）
      extraDistance: 0,
      fov: { min: 30, max: 80 },
      maxTurn: 12,
      edgeGuard: 0,
      text: 'top',
      belowText: false,              // ポスターの形では Unreal の構図のまま（縦長スマホの belowText が混ざらないように）
    },
    {
      // ほぼ正方形〜少し横長（タブレット横・小さめのブラウザの窓など）。文字を左の列にすると場面が右の細い所に
      // 押し込まれて小さくなるので、文字は上に置き、その下の画面いっぱいに場面を大きく映します。
      name: 'square', label: 'ほぼ正方形',
      aspect: 1.15,
      margin: { top: 0.03, bottom: 0.05, left: 0.04, right: 0.04 },
      weight: { floor: 0.35, globe: 1, originals: 1 },
      center: { x: 1, y: 1 },
      lookOffset: { x: 0, y: 0 },
      closer: 300,
      fit: 1,
      extraDistance: 0,
      fov: { min: 40, max: 56 },
      maxTurn: 20,
      edgeGuard: 0.02,
      text: 'top',
      belowText: true,               // true = 上の文字（タイトル・説明・スクロール）の下に場面を収める（文字の高さは自動で測ります）
    },
    {
      name: 'tablet', label: 'タブレット横',
      aspect: 1.5,
      margin: { top: 0.12, bottom: 0.06, left: 0.08, right: 0.06 },
      weight: { floor: 0.35, globe: 1, originals: 1 },
      center: { x: 1, y: 1 },
      lookOffset: { x: 0, y: 0 },
      closer: 200,
      fit: 1,
      extraDistance: 0,
      fov: { min: 40, max: 56 },
      maxTurn: 20,                   // 文字の列の横へ場面を寄せるため、少し大きめ
      edgeGuard: 0.02,
      text: 'left',
    },
    {
      name: 'desktop', label: 'パソコン',
      aspect: 1.778,
      margin: { top: 0.12, bottom: 0.06, left: 0.12, right: 0.06 },
      weight: { floor: 0.35, globe: 1, originals: 1 },
      center: { x: 1, y: 1 },
      lookOffset: { x: 0, y: 0 },
      closer: 300,
      fit: 1,
      extraDistance: 0,
      fov: { min: 38, max: 50 },
      maxTurn: 22,                   // 文字の列の横へ場面を寄せるため、少し大きめ
      edgeGuard: 0.02,
      text: 'left',
    },
    {
      name: 'wide', label: '横長ワイド',
      aspect: 2.4,
      margin: { top: 0.10, bottom: 0.06, left: 0.14, right: 0.08 },
      weight: { floor: 0.35, globe: 1, originals: 1 },
      center: { x: 1, y: 1 },
      lookOffset: { x: 0, y: 0 },
      closer: 300,
      fit: 1,
      extraDistance: 0,
      fov: { min: 34, max: 46 },
      maxTurn: 20,                   // 文字の列の横へ場面を寄せるため、少し大きめ
      edgeGuard: 0.02,
      text: 'left',
    },
  ],

  // ---------------------------------------------------------------- スマホ横（背の低い横長画面）
  // 横長で、画面の高さが maxHeight 以下ならこの構図になります。fadeHeight までの間は なめらかに混ざります。
  // 文字のカードを左端に細く並べるので（style.css の html[data-text="side"]）、3D の場面は右側に寄せます。
  // margin.left は最小の余白です。実際のカードの幅（画面の 40% くらい）は自動で測って、その右側に場面を置きます。
  phoneLandscape: {
    name: 'phone-landscape', label: 'スマホ横',
    maxHeight: 520,                // この高さ（CSS ピクセル）以下は 完全に「スマホ横」
    fadeHeight: 700,               // この高さ以上は「スマホ横」を使わない（間は混ぜる）
    minAspect: 1.25,               // これより縦長なら「スマホ横」を使わない
    fadeAspect: 0.15,              // minAspect より これだけ縦長な所から、なめらかに混ざり始める
    margin: { top: 0.08, bottom: 0.05, left: 0.44, right: 0.04 },
    weight: { floor: 0.3, globe: 1, originals: 1 },
    center: { x: 1, y: 1 },
    lookOffset: { x: 0, y: 0 },
    closer: 300,
    fit: 1,
    extraDistance: 0,
    fov: { min: 34, max: 46 },
    maxTurn: 26,                 // 右側へ大きく寄せるので、大きめ
    edgeGuard: 0.02,
    text: 'side',
  },

  // ---------------------------------------------------------------- 物が落ちてきて着地する範囲
  // 雨（タップ・スクロール）で落ちてくる物は、画面のこの範囲に見える床に着地します（画面の中心が 0、端が 1）。
  // 構図の余白（上の margin）の内側を、slack だけ広げた範囲と、ここの範囲の 重なった部分が使われます。
  // ただし文字の列の側は広げず（カードの後ろには落ちない）、スマホのブラウザのバーに隠れる所にも落ちません。
  landing: {
    side: 0.85,                    // 左右の端から内側（0.85 = 端から 7.5% は使わない）
    top: 0.75,                     // 上はここまで
    bottom: 0.9,                   // 下はここまで
    slack: 0.08,                   // 余白の内側を、これだけ広げて使う
  },

  // ---------------------------------------------------------------- 端末の性能ランク（高・中・低）
  // 端末は自動で「高 high・中 mid・低 low」に分けられます（パソコンか、コア数、メモリ、GPU の名前で判断）。
  //   pixelRatioMax … 画面の細かさの上限（2 = くっきり・重い、1 = 粗め・軽い）
  //   shadows       … 影。'soft' = やわらかい影、'pcf' = ふつうの影、'off' = 影なし
  //   shadowMapSize … 影の細かさ（2048 / 1024 / 512）
  //   blur          … 奥をぼかす（Unreal の被写界深度）。スマホは常に なし（ユーザーの決定）
  //   msaa          … ギザギザを消す強さ（4 / 2 / 0）
  //   floorTarget   … 床に置いておく物の数。高 = 37（Unreal と同じ）、低 = 25（スマホ用にユーザーが決めた数）
  //                   ※ 開いたときに一度だけ決まります（最初の並びが この数で作られるため）
  //   maxFalling    … 同時に空中を落ちている物の 最大数
  //   maxActive     … 空中と床を合わせた物の 最大数
  //   poolSize      … すぐ落とせるように 先に読み込んでおくモデルの数
  //   poolSpare     … 使っていないモデルを、捨てずに取っておく数
  //   maxLoads      … 同時にダウンロードするモデルの数
  //   shiftReserve  … 変身する物のために 先に読み込んでおくモデルの数（poolSize とは別に）
  //   fineAssets    … true = 細かい形と大きい色の画像（assets_web/fine）を使う。false = 軽い形と小さい画像（assets_web）
  //                   強いパソコン（高）だけ true（ユーザーの決定）。最初に読むデータは 約 7.6 MB（軽い方は 約 3.3 MB）
  tiers: {
    high: {
      label: '高',
      pixelRatioMax: 2,
      shadows: 'soft', shadowMapSize: 2048,
      blur: true, msaa: 4,
      floorTarget: 37,
      maxFalling: 40, maxActive: 120,
      poolSize: 12, poolSpare: 10, maxLoads: 3, shiftReserve: 4,
      fineAssets: true,
    },
    mid: {
      label: '中',
      pixelRatioMax: 1.5,
      shadows: 'pcf', shadowMapSize: 1024,
      blur: true, msaa: 4,
      floorTarget: 31,
      maxFalling: 25, maxActive: 90,
      poolSize: 9, poolSpare: 6, maxLoads: 2, shiftReserve: 4,
      fineAssets: false,
    },
    low: {
      label: '低',
      pixelRatioMax: 1.25,
      shadows: 'off', shadowMapSize: 512,
      blur: false, msaa: 0,
      floorTarget: 25,
      maxFalling: 15, maxActive: 60,
      poolSize: 6, poolSpare: 4, maxLoads: 2, shiftReserve: 3,
      fineAssets: false,
    },
  },

  // タッチ操作の端末（スマホ・タブレット）は、ランクに関係なく ここの制限がかかります（ユーザーの決定）。
  touch: {
    floorTargetMax: 25,            // 床に置く物は 最大 25 個
    blur: false,                   // 奥のぼかしは なし
    msaa: 0,                       // ギザギザ消しは なし（画面が細かいので目立たず、軽くなる）
    shiftReserveMax: 3,            // 変身用に先に読み込んでおくモデルは 最大 3 個
  },

  // 性能ランクの判定に使う目安
  detect: {
    weakGpu: /(Mali-[24T]|Mali-G[35]\d\b|Adreno \(TM\) [2-5]\d\d|Adreno [2-5]\d\d|PowerVR|SGX|SwiftShader|llvmpipe|softpipe|Software|Microsoft Basic Render|Intel.*(HD|GMA).*(Graphics )?[2-5]\d{3})/i,
    strongGpu: /(RTX|GTX|Radeon RX|Radeon Pro|Apple M\d|Arc A\d)/i,
    phoneMaxShortSide: 540,        // 画面の短い辺がこれ以下（CSS ピクセル）の タッチ端末は「スマホ」
  },

  // ---------------------------------------------------------------- 重いときの自動調整
  // 平均の速さが minFps を seconds 秒 下回り続けたら、1 段ずつ軽くします：
  //   画面の細かさ（pixelRatio）を下げる → 影を粗く → 影を消す → 奥のぼかしを消す。
  // 場面がリセットされることはありません。
  // 1 段軽くしても速くならないとき（省電力モードなどで 30fps に固定されている端末）は、その 1 段を元に戻して、
  // それ以上は軽くしません（画面がぼやけるだけなので）。
  fpsGovernor: {
    enabled: true,
    minFps: 45,                    // これより遅いと軽くする（1 秒あたりのコマ数）
    minGain: 0.1,                  // 1 段軽くしたあと、これだけ（0.1 = 10%）速くならなければ 元に戻して止める
    seconds: 3,                    // この秒数の平均で判断
    waitSeconds: 3,                // 開いた直後と、1 段軽くした直後は この秒数 待ってから測る
    pixelRatioStep: 0.75,          // 画面の細かさを 1 段でこの倍に（0.75 倍）
    minPixelRatio: 0.75,           // 画面の細かさは これより下げない
  },

  // ---------------------------------------------------------------- 影
  shadow: {
    intensity: 0.7,                // 影の濃さ（0 = なし、1 = 太陽の光が完全にさえぎられる）
    bias: -0.0004,                 // 影の「しま模様」を防ぐ調整（ふつうは変えない）
    normalBias: 0.02,
    liftCm: 150,                   // 床の上この高さまでの物の影が、影の範囲に入るようにする（cm）
    paddingCm: 40,                 // 影の範囲を、床と地球のまわりに これだけ広げる（cm）
  },
};
