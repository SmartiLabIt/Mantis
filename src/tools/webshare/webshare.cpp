// Mantis - tool "webshare": SD card file sharing over Wi-Fi. See webshare.h.
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
#include "tools/webshare/webshare.h"

#include <Arduino.h>
#include <Preferences.h>
#include <SD.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <esp_random.h>

#include <cstdio>
#include <cstring>

#include "core/console.h"
#include "core/log.h"
#include "core/tool.h"
#include "core/wifi_radio.h"
#include "drivers/sdcard.h"
#include "hal/hal.h"

namespace mantis {

namespace webshare {

namespace {

bool g_active = false;
volatile bool g_run = false;
TaskHandle_t g_task = nullptr;
volatile bool g_taskDone = false;  // the server task has freed the server and waits to be deleted
WebServer* g_server = nullptr;
char g_ssid[20] = "";
char g_pass[16] = "";
sdcard::Info g_info{};  // cached (SD.usedBytes scans the FAT - too slow to run per request)
bool g_haveInfo = false;
uint32_t g_startMs = 0;        // when the AP came up
uint32_t g_lastClientMs = 0;   // when a client was last seen joined
bool g_everClient = false;

constexpr char kUrl[] = "http://192.168.4.1/";
constexpr uint32_t kIdleStopMs = 5u * 60u * 1000u;  // auto-off 5 min after the last client leaves

// The served page: a responsive file browser with the Mantis logo, an in-page yes/no modal and
// toasts (no native alert/confirm). Dark theme, mobile-first. Kept in flash (PROGMEM) and sent with
// send_P, so it costs no heap.
const char kPage[] PROGMEM = R"PAGE(<!DOCTYPE html><html lang=en><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name=color-scheme content=dark><title>Mantis - SD card</title>
<style>
:root{--bg:#0a0e15;--fg:#eef2f8;--dim:#8b96a6;--acc:#2dd8f0;--acc2:#2f78f0;--pan:#111826;--pan2:#0d1420;--sep:#1d2838;--err:#ff5c6a}
*{box-sizing:border-box}html,body{margin:0}
body{background:radial-gradient(1100px 560px at 50% -12%,#10233c,var(--bg)) fixed;color:var(--fg);font:16px/1.45 -apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,system-ui,sans-serif;-webkit-font-smoothing:antialiased;padding-bottom:46px}
header{position:sticky;top:0;z-index:5;display:flex;align-items:center;gap:13px;padding:14px 16px;background:linear-gradient(180deg,rgba(17,24,38,.96),rgba(10,14,21,.82));backdrop-filter:blur(9px);border-bottom:1px solid var(--sep)}
.logo{width:34px;height:34px;flex:none;filter:drop-shadow(0 0 7px rgba(45,216,240,.45))}
.brand{font-weight:700;font-size:19px;letter-spacing:.3px}.tag{font-size:12px;color:var(--dim);margin-top:1px}
.space{display:flex;align-items:center;gap:10px;padding:9px 16px;font-size:12.5px;color:var(--dim)}
.meter{flex:1;height:6px;background:var(--pan2);border-radius:5px;overflow:hidden}
.meter i{display:block;height:100%;width:0;background:linear-gradient(90deg,var(--acc2),var(--acc));transition:width .3s}
.tools{position:sticky;top:61px;z-index:4;display:flex;gap:8px;padding:10px 14px;background:rgba(10,14,21,.92);backdrop-filter:blur(9px);border-bottom:1px solid var(--sep)}
.crumb{flex:1;min-width:0;color:var(--acc);font-size:13.5px;word-break:break-all;background:var(--pan2);border:1px solid var(--sep);border-radius:10px;padding:9px 11px;display:flex;align-items:center}
.btn{appearance:none;background:var(--pan);color:var(--fg);border:1px solid var(--sep);border-radius:10px;padding:9px 13px;font-size:14px;font-weight:600;cursor:pointer;white-space:nowrap}
.btn:active{transform:translateY(1px)}.btn.g{color:var(--acc);border-color:#1c3a52}.btn.d{color:var(--err);border-color:#4a2530}
.btn.solid{background:linear-gradient(135deg,var(--acc),var(--acc2));color:#04121a;border:0;box-shadow:0 3px 16px rgba(45,216,240,.28)}
.btn.solidd{background:linear-gradient(135deg,#ff8088,var(--err));color:#180608;border:0}
.list{padding:10px 12px;display:flex;flex-direction:column;gap:9px;max-width:760px;margin:0 auto}
.item{display:flex;align-items:center;gap:12px;padding:12px;background:linear-gradient(180deg,var(--pan),var(--pan2));border:1px solid var(--sep);border-radius:14px}
.item.dir{border-color:#1c3a52}
.ic{width:26px;height:26px;flex:none;fill:var(--dim)}.item.dir .ic{fill:var(--acc);filter:drop-shadow(0 0 5px rgba(45,216,240,.4))}
.meta{flex:1;min-width:0}.name{font-size:15px;word-break:break-all;line-height:1.25}
.item.dir .name{color:var(--acc)}.item.dir .meta{cursor:pointer}.size{font-size:12px;color:var(--dim);margin-top:2px}
.get{text-decoration:none;color:#04121a;background:linear-gradient(135deg,var(--acc),var(--acc2));border-radius:10px;padding:9px 14px;font-size:13px;font-weight:700;white-space:nowrap;box-shadow:0 3px 14px rgba(45,216,240,.26)}
.trash{appearance:none;background:transparent;border:1px solid #3a2730;border-radius:10px;padding:8px;cursor:pointer;display:flex}
.trash svg{width:18px;height:18px;fill:var(--err)}.empty{padding:40px 16px;text-align:center;color:var(--dim)}
footer{position:fixed;bottom:0;left:0;right:0;text-align:center;font-size:11px;color:var(--dim);padding:9px;background:linear-gradient(0deg,var(--bg) 60%,transparent)}
.modal{position:fixed;inset:0;z-index:20;display:none;align-items:center;justify-content:center;padding:18px;background:rgba(3,6,12,.66);backdrop-filter:blur(3px)}
.modal.show{display:flex}
.card{width:100%;max-width:400px;background:linear-gradient(180deg,var(--pan),var(--pan2));border:1px solid var(--sep);border-radius:18px;padding:20px;box-shadow:0 22px 60px rgba(0,0,0,.5);animation:pop .16s ease}
@keyframes pop{from{transform:scale(.94);opacity:.4}to{transform:scale(1);opacity:1}}
.mt{font-size:17px;font-weight:700;margin-bottom:8px}.mm{color:var(--dim);font-size:14px;word-break:break-all;margin-bottom:18px}
.mb{display:flex;gap:10px;justify-content:flex-end}
.toast{position:fixed;left:50%;bottom:58px;transform:translate(-50%,20px);z-index:30;background:#111826;border:1px solid var(--sep);border-radius:11px;padding:11px 16px;font-size:14px;opacity:0;pointer-events:none;transition:.2s;max-width:90%;box-shadow:0 10px 30px rgba(0,0,0,.45)}
.toast.show{opacity:1;transform:translate(-50%,0)}.toast.err{border-color:#4a2530;color:var(--err)}
</style></head><body>
<header><svg class=logo viewBox="0 0 1132 1132" aria-hidden=true><defs><linearGradient id=lg x1=0 y1=0 x2=1 y2=1><stop offset=0 stop-color="#2fe0f5"/><stop offset=1 stop-color="#2f78f0"/></linearGradient></defs><path fill="url(#lg)" d="M257.5 1084.6C236.7 1074.8 210.2 1043.3 191.7 1006.3C173.9 970.9 151.5 907.9 143 869.5C135.8 837 145.1 812.2 196.8 726.6C238.3 658 252.1 639.5 267.4 632C284 623.8 306.3 628.4 324 643.6C337.8 655.4 351.1 673.5 418.2 772C459.3 832.2 483.7 869.1 497.4 891.6L504.2 902.8L503.1 912.1C501 929.3 498 946.3 493.5 966C488.1 989.2 486.7 994.3 485.2 994.8C484.6 995 482.3 991.8 479.9 987.8C474.6 978.6 464.7 963.8 440.5 929C392.2 859.5 358.5 812.4 324.6 767C315.8 755.2 302.8 737.1 295.7 726.8C288.6 716.4 282.5 708 282 708C281.6 708 278.7 713.1 275.8 719.2C272.8 725.4 267.1 736.4 263 743.5C245.8 774.2 239.2 786.5 231.4 802.5C222.5 821 215.1 838.4 212.6 846.9C209.4 857.8 211.1 869.9 218.4 889C220.4 894.1 221.7 898.7 221.3 899.1C220.8 899.6 218 899.3 215 898.5C208.7 896.8 204.4 896.6 203.6 897.9C202.1 900.2 208.7 914.7 218.8 931.3C223.1 938.3 225 942.4 224.4 943C223.7 943.7 221.5 943.7 218.1 943C211.3 941.7 211.3 941.7 210.7 943.5C209.2 947.3 217.1 966.5 224.9 978C229.1 984.1 228.9 985.8 224.2 986.5C218 987.6 217.7 987.8 218.4 990.8C219.9 996.8 227.5 1016.1 232.5 1026.5C241.6 1045.2 251.7 1060.7 263.4 1074C270.6 1082.2 271.5 1083.7 270 1085.5C268.2 1087.7 263.2 1087.3 257.5 1084.6ZM864.7 1086.3C863 1084.6 864.5 1081.6 870 1075.3C886.6 1056.7 903.7 1026.7 913 1000C916.7 989.4 916.6 987 912.2 987C910.7 987 908.5 986.4 907.5 985.6C905.6 984.3 905.7 984 909.2 978.7C917.5 966.2 925.2 947.5 923.6 943.5C923.3 942.5 922.3 942.1 921.3 942.4C920.3 942.7 917.4 943.2 914.8 943.6C908.4 944.4 908.5 943.2 915.4 931.6C922.1 920.3 929.8 904.6 930.6 900.2C931.2 897.2 931.1 897 928.4 897C926.8 897 923.1 897.7 920.1 898.5C914.6 899.9 913 899.8 913 897.8C913 897.2 914.8 891.9 917 886C919.1 880.1 921.7 871.1 922.6 866.1C924.1 857.6 924.1 856.4 922.7 850.4C918.8 834.6 900.6 795.9 879.4 758.4C872.9 746.9 864.3 730.9 860.3 722.8C856.2 714.6 852.6 708 852.2 708C851.7 708 846.7 714.9 841 723.2C835.3 731.6 825.6 745.2 819.5 753.5C789 794.6 746.5 853.5 718.8 893C675.9 954.4 665 970.3 657.6 982.8C651 993.7 649.4 995.7 648.3 994.7C646.4 992.7 636.4 946.6 633 924C629.8 902.1 629.3 904 642 883.6C652.3 867.1 686.9 814.6 705.5 787.5C788.9 665.5 792.9 659.9 807 646.7C816.1 638.1 828.8 631 838.6 629C847.6 627.1 858.4 628.1 865.5 631.3C880.8 638.4 887.8 647 919.2 697C946.5 740.6 966.5 775.1 977.4 797.5C993.4 830.4 996.6 848.1 990.6 872.4C977 928.1 950.2 996.8 928.7 1031C909.2 1062.1 882.2 1087 868 1087C866.6 1087 865 1086.7 864.7 1086.3ZM483.4 1056.9C483.1 1056.4 485.6 1047.9 488.9 1038.1C505.2 989.8 517.3 927.8 515.8 901.2C515.1 888.7 513.6 886 474.2 825.7C461.7 806.6 456 797.1 456 795.2C456 793.7 462.1 767.9 469.6 738C477 708 483.4 681.9 483.7 680C484.2 676.8 483.2 674.9 474.3 661.5C457.5 636.3 425.5 584.2 423.5 578.7C422.4 576.1 424.4 576.5 436.7 581.5C442.8 583.9 450.7 586.7 454.2 587.5L460.7 589.2L476.3 606.3C492.5 624.2 524.7 656.6 538.5 669C548.7 678.1 565.7 691 567.5 691C569.7 691 585.6 678.6 599.8 665.8C618.2 649.1 648.9 617.4 668.7 594.7C672.6 590.2 673.6 589.6 682.7 587C688.1 585.4 696.3 582.5 700.8 580.6C711.5 576 712.6 576 710.4 580.2C705.5 589.6 675.9 637.8 659.6 662.8C654.9 670.1 651 676.9 651 677.9C651 679 657.3 705.2 665 736.3C672.7 767.3 679 793.9 679 795.4C679 797 676.2 802.2 671.8 808.8C654.9 833.9 625.6 880 622.7 886C619.8 891.9 619.5 893.5 619.2 904C618.3 931.4 628.9 986.1 644.7 1035.2C648.4 1046.6 651 1056.3 650.6 1056.7C649.5 1057.9 484.1 1058 483.4 1056.9ZM554.8 663.2C538.5 648.9 477.6 588.6 478.1 587.2C478.3 586.6 480.7 584.7 483.5 582.8C490.6 578 495.4 571.2 498.8 560.6C502.9 548.2 504 538.8 504.1 516C504.3 494.2 503 480.2 499.3 462.6C493.6 435.2 484.1 414 459.6 373.5C455.9 367.5 453.1 361.9 453.2 361C453.5 359.7 459.1 359.4 497 358.7C547.2 357.9 681.1 358.8 682.4 360C682.8 360.4 679.2 367.5 674.3 375.7C653.8 409.6 643.2 431.4 638.5 449C632.2 473.1 629.4 499 630.4 524.8C631.7 557.4 637.8 574.5 651.1 583.1C653.8 584.9 656 586.9 656 587.7C656 590.8 570.6 674 567.5 674C567.2 674 561.5 669.2 554.8 663.2ZM451 574.7C429.2 568.7 387.5 547.1 361 528.2C340.9 513.9 322.1 496 309.7 479.5C302.1 469.3 291.8 449.5 289.6 440.5C282.4 411.9 288.1 386.9 306 368.9C312.1 362.7 315.2 360.5 323 356.7C334.7 351.1 341.4 349.6 355 349.7C402.1 350.1 454.5 385.4 476 431.3C488.6 458.1 494.8 491.4 493.7 525.9C492.9 549.6 490.2 560.9 483.5 568.8C476.9 576.7 465.6 578.7 451 574.7ZM660.7 575.7C655.1 573.9 650.3 569.5 647.1 563.2C633.8 536.5 640 468 659.2 429.6C675.1 397.8 703.1 372.4 737.7 358.5C757.4 350.6 780.3 347.9 796.9 351.4C807.9 353.8 819.5 360.3 828 368.9C841.2 382.2 847.4 397.7 847.3 417.5C847.3 445.6 835.2 470.5 808.1 498.4C786 521 758.8 540.2 723.6 557.9C691.9 573.9 672.5 579.3 660.7 575.7ZM409.8 469.1C417.8 465 422.1 457.8 422.2 448.7C422.2 438.4 418.3 431.8 409.7 427.5C397.5 421.5 383.6 426.1 377.6 438.2C371.1 451.3 378 466.2 393 471.1C396.7 472.3 405.6 471.2 409.8 469.1ZM742.2 470.6C756.1 466.5 762.8 451.5 756.6 438.5C752.3 429.4 745.4 425 735.5 425C728.8 425 724.7 426.6 719.5 431.1C706.2 442.8 711.2 465.2 728.4 470.6C733.8 472.3 736.7 472.3 742.2 470.6ZM433 368.9C427.2 365 420.4 360.8 417.9 359.5L413.3 357.1L411.6 348.3C401.5 297 374 247.6 342.1 223.4C332 215.8 316.8 208 305.5 204.8C294.7 201.7 268.9 201.5 259.5 204.4C226.3 214.7 201.7 239.5 189.1 275.5C187.3 280.4 185.7 284.6 185.5 284.8C184.6 285.7 159.8 276.6 159.2 275.2C158.3 272.7 162.9 259 169 246.5C176.1 231.9 184.9 219.3 195.5 208.6C206.6 197.4 215.5 191 229.5 184C269.1 164.4 313 167.7 351.5 193.2C393 220.5 426.7 277.1 439.4 340.5C442.4 355.4 444.3 369.6 443.8 373.2L443.5 376L433 368.9ZM690 373C690 365.2 695.4 335.7 699.4 321.3C717.5 257 753 207.1 796 185.5C831.9 167.5 868.7 166.9 903.4 183.9C935.5 199.5 959.1 227 971.5 263.3C973.5 269.3 975 274.7 974.7 275.3C974.1 276.8 949.5 285.4 948.2 284.6C947.6 284.3 946.2 280.8 945.1 277C933.9 240.1 903.5 210.7 869 203.4C865.4 202.7 857.7 202 851.9 202C823.3 202 795.3 216 772.4 242.1C751.7 265.5 731.7 307.4 723.5 344.5C721.9 352 720.3 356.9 719.3 357.5C718.5 358.1 711.7 362.4 704.3 367.2C696.9 372.1 690.7 376 690.4 376C690.2 376 690 374.6 690 373ZM115.6 256.6C108.6 254.1 102.5 251.9 102.2 251.5C101.1 250.5 108.6 229.6 114.5 217.4C124.1 197 137.3 178.7 153.6 163C170.4 146.9 182.2 138.4 200.7 129.4C229.6 115.3 263.3 108.6 293.5 110.9C330.8 113.8 363.7 126 392.7 147.7C409.2 160 427.3 179.8 438.8 198C447.4 211.6 462.6 246.7 460.8 248.5C460.4 248.9 454.4 251.2 447.4 253.6C437.1 257.2 434.4 257.8 433.5 256.8C432.8 256.1 431.3 252.6 430 249C421.5 224.7 404.3 198.9 385.2 181.7C357.8 157.1 323.6 142.9 288 141.3C245.1 139.4 204.7 155.4 173.5 186.5C167.5 192.6 159.5 201.8 155.8 207C148.2 217.7 137.5 238.5 133.4 250.5C131.9 254.9 130.2 259.1 129.6 259.7C128.7 260.7 125.7 260 115.6 256.6ZM1003.5 259.8C1003.3 259.1 1001.6 254.4 999.9 249.5C996 238.1 986.7 219.8 979.8 209.8C956.7 176.3 923.4 153.6 883.5 144.4C872.6 141.8 869.7 141.6 853 141.6C837.7 141.6 832.8 142 824.3 143.8C784.9 152.3 751.2 173.7 728.3 204.7C718.2 218.3 705.2 243.2 702.5 254.3C702.1 255.9 701.2 257.4 700.5 257.6C699.2 258.1 676.4 250.6 674.5 249C672.8 247.6 673.7 244.5 679.6 229.7C689.9 204.1 708 177.2 726.8 159.9C746.2 142 771.4 127.4 797.1 119.2C842.9 104.5 891.6 108.7 935.9 131C978.7 152.5 1012.3 192.2 1029 240.9C1031.6 248.7 1032 250.5 1030.8 251.5C1030.1 252.3 1025 254.4 1019.5 256.3C1006 260.9 1004.1 261.3 1003.5 259.8ZM55.5 236.6L42.5 233.4L42.7 229.7C43.1 223.3 52.9 196 60 181.5C72.4 156.3 88.8 133.9 108.7 115C146.8 78.9 191.8 56.7 243.5 48.5C257.3 46.3 289.9 45.4 303 46.9C391.3 57.1 466.2 110 500.8 186.4C507.2 200.5 514.9 223.4 515.2 229.3L515.5 233.5L506.5 235.7C501.6 236.9 495.2 238.2 492.4 238.6L487.2 239.3L485.6 233.4C478.3 207.1 464.3 179.7 447 158C439.3 148.3 420.4 129.7 411.5 122.9C380.3 99 344.3 84.3 304.7 79C293 77.5 264.8 77.8 251.9 79.6C196.1 87.3 144.6 116.7 110.3 160.2C96.8 177.3 83.5 202.4 76 225C72 237.2 70.6 240.2 69 239.9C68.7 239.8 62.7 238.3 55.5 236.6ZM1062.7 239.2C1062.5 238.8 1060.2 232.1 1057.6 224.3C1022.4 118 909 56.5 800.6 84.9C729.4 103.5 673.2 156.5 651.8 224.9C647.1 240.1 647.6 239.3 642.7 238.7C635.6 237.8 619.8 234.2 618.8 233.2C618.3 232.7 619.5 227.1 621.6 219.9C633 180.6 651.1 149.2 679 120.7C699.7 99.4 718 86.1 745 72.6C778.1 56.2 810.9 47.7 846.5 46.3C895.7 44.5 945.9 58.6 988 86.1C1037.8 118.7 1072 164 1088.5 219.2C1090.5 225.8 1091.9 231.8 1091.7 232.5C1091.4 233.2 1085.2 235.1 1077.8 236.9C1063.1 240.3 1063.3 240.3 1062.7 239.2Z"/></svg>
<div><div class=brand>Mantis</div><div class=tag>SD card over Wi-Fi</div></div></header>
<div class=space><span id=su>&hellip;</span><div class=meter><i id=mi></i></div></div>
<div class=tools><button class="btn g" id=up>&uarr; Up</button><div class=crumb id=crumb>/</div><button class="btn d" id=fmt>Format</button></div>
<div class=list id=list></div>
<footer>&copy; 2026 SmartiLab &middot; smartilab.it</footer>
<div class=modal id=modal><div class=card><div class=mt id=mt></div><div class=mm id=mm></div><div class=mb><button class=btn id=mno>Cancel</button><button class=btn id=mok>OK</button></div></div></div>
<div class=toast id=toast></div>
<script>
const E=s=>document.getElementById(s);let path='/';
const FOLDER='<svg class=ic viewBox="0 0 24 24"><path d="M10 4H4a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h16a2 2 0 0 0 2-2V8a2 2 0 0 0-2-2h-8l-2-2z"/></svg>';
const FILE='<svg class=ic viewBox="0 0 24 24"><path d="M7 2h7l5 5v13a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2z"/></svg>';
const TRASH='<svg viewBox="0 0 24 24"><path d="M9 3h6l1 2h4v2H4V5h4l1-2zM6 9h12l-1 11a2 2 0 0 1-2 2H9a2 2 0 0 1-2-2L6 9z"/></svg>';
function hs(b){if(b>=1073741824)return(b/1073741824).toFixed(1)+' GB';if(b>=1048576)return(b/1048576).toFixed(1)+' MB';if(b>=1024)return(b/1024).toFixed(0)+' KB';return b+' B'}
function esc(s){return s.replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]))}
let tt;function toast(m,e){const t=E('toast');t.textContent=m;t.className='toast show'+(e?' err':'');clearTimeout(tt);tt=setTimeout(()=>t.className='toast',2600)}
function ask(title,msg,danger){return new Promise(res=>{E('mt').textContent=title;E('mm').textContent=msg;const ok=E('mok');ok.textContent=danger?'Delete':'OK';ok.className='btn '+(danger?'solidd':'solid');const m=E('modal');m.classList.add('show');
 const done=v=>{m.classList.remove('show');ok.onclick=E('mno').onclick=m.onclick=null;res(v)};
 ok.onclick=()=>done(true);E('mno').onclick=()=>done(false);m.onclick=e=>{if(e.target===m)done(false)}})}
async function load(){const L=E('list');let r;try{r=await fetch('/api/list?path='+encodeURIComponent(path))}catch(e){L.innerHTML='<div class=empty>Connection lost</div>';return}
 if(!r.ok){L.innerHTML='<div class=empty>Error reading folder</div>';return}
 const d=await r.json();path=d.path;E('crumb').textContent=path;E('su').textContent=hs(d.used)+' used of '+hs(d.total);E('mi').style.width=(d.total?Math.min(100,100*d.used/d.total):0)+'%';
 L.innerHTML='';if(!d.entries.length){L.innerHTML='<div class=empty>Empty folder</div>';return}
 d.entries.sort((a,b)=>(b.dir-a.dir)||a.name.localeCompare(b.name));
 for(const e of d.entries){const full=(path==='/'?'':path)+'/'+e.name;const it=document.createElement('div');it.className='item'+(e.dir?' dir':'');
  let h=(e.dir?FOLDER:FILE)+'<div class=meta><div class=name>'+esc(e.name)+'</div><div class=size>'+(e.dir?'folder':hs(e.size))+'</div></div>';
  if(!e.dir)h+='<a class=get href="/api/download?path='+encodeURIComponent(full)+'">Get</a>';
  h+='<button class=trash aria-label=Delete>'+TRASH+'</button>';it.innerHTML=h;
  if(e.dir)it.querySelector('.meta').onclick=()=>{path=full;load()};
  it.querySelector('.trash').onclick=()=>del(full,e.dir);L.appendChild(it)}}
async function del(p,dir){if(!await ask('Delete '+(dir?'folder':'file'),p,true))return;
 const r=await fetch('/api/delete?path='+encodeURIComponent(p),{method:'POST'});if(r.ok){toast('Deleted');load()}else toast('Delete failed',1)}
E('up').onclick=()=>{if(path==='/')return;path=path.slice(0,path.lastIndexOf('/'))||'/';load()};
E('fmt').onclick=async()=>{if(!await ask('Format SD card','This erases every file and folder. It cannot be undone.',true))return;
 const r=await fetch('/api/format',{method:'POST'});if(r.ok){toast('Card formatted');path='/';load()}else toast('Format failed',1)};
load();
</script></body></html>)PAGE";

void buildSsid() {
    if (g_ssid[0] != '\0') return;
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(g_ssid, sizeof(g_ssid), "Mantis-%02X%02X", mac[4], mac[5]);
}

// A per-unit AP password: a random six-digit number generated once and kept in NVS, so each Mantis
// has its own, it is not guessable from the network name, and it stays the same for that unit.
// Format: "mantis-123456".
void ensurePassword() {
    if (g_pass[0] != '\0') return;
    Preferences p;
    p.begin("webshare", false);
    uint32_t n = p.isKey("pwn") ? p.getUInt("pwn", 0) : 0;  // isKey: no error log on first run
    if (n < 100000 || n > 999999) {
        n = 100000 + (esp_random() % 900000);  // generated once, then kept for this unit
        p.putUInt("pwn", n);
    }
    p.end();
    snprintf(g_pass, sizeof(g_pass), "mantis-%06lu", static_cast<unsigned long>(n));
}

void refreshInfo() { g_haveInfo = sdcard::info(g_info); }

// Auto-off: an AP left on with nobody connected stops itself after kIdleStopMs. Run from the tool's
// loop (so it works even when the screen is closed). The timer resets while a client is joined.
void tick() {
    if (!g_active) return;
    if (WiFi.softAPgetStationNum() > 0) {
        g_everClient = true;
        g_lastClientMs = millis();
        return;
    }
    const uint32_t idleSince = g_everClient ? g_lastClientMs : g_startMs;
    if (millis() - idleSince > kIdleStopMs) {
        MLOGI("webshare", "no clients for 5 min - auto stop");
        stop();
    }
}

// A request path must be absolute and must not climb out of the card with "..".
bool safePath(const String& p) {
    if (p.length() == 0 || p[0] != '/') return false;
    if (p.indexOf("..") >= 0) return false;
    return true;
}

String jsonEscape(const String& s) {
    String o;
    o.reserve(s.length() + 4);
    for (size_t i = 0; i < s.length(); ++i) {
        const char c = s[i];
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (static_cast<uint8_t>(c) >= 0x20) o += c;  // drop control bytes
    }
    return o;
}

// Delete a file, or a folder and everything under it. Returns true if the target is gone afterwards.
bool removeRecursive(const String& path) {
    File f = SD.open(path);
    if (!f) return false;
    if (!f.isDirectory()) { f.close(); return SD.remove(path); }
    for (File c = f.openNextFile(); c; c = f.openNextFile()) {
        const String leaf = c.name();
        c.close();
        removeRecursive(path == "/" ? ("/" + leaf) : (path + "/" + leaf));
    }
    f.close();
    return SD.rmdir(path);
}

void handleRoot() { g_server->send_P(200, "text/html", kPage); }

void handleList() {
    String path = g_server->hasArg("path") ? g_server->arg("path") : "/";
    if (!safePath(path)) { g_server->send(400, "application/json", "{\"error\":\"bad path\"}"); return; }
    File d = SD.open(path);
    if (!d || !d.isDirectory()) {
        if (d) d.close();
        g_server->send(404, "application/json", "{\"error\":\"not a folder\"}");
        return;
    }
    char ub[24], tb[24];
    snprintf(ub, sizeof(ub), "%llu", g_haveInfo ? static_cast<unsigned long long>(g_info.usedBytes) : 0ULL);
    snprintf(tb, sizeof(tb), "%llu", g_haveInfo ? static_cast<unsigned long long>(g_info.totalBytes) : 0ULL);
    String out;
    out.reserve(512);
    out += "{\"path\":\"";
    out += jsonEscape(path);
    out += "\",\"used\":";
    out += ub;
    out += ",\"total\":";
    out += tb;
    out += ",\"entries\":[";
    bool first = true;
    for (File f = d.openNextFile(); f; f = d.openNextFile()) {
        if (!first) out += ",";
        first = false;
        out += "{\"name\":\"";
        out += jsonEscape(f.name());
        out += "\",\"size\":";
        out += String(static_cast<uint32_t>(f.size()));
        out += ",\"dir\":";
        out += f.isDirectory() ? "true" : "false";
        out += "}";
        f.close();
    }
    d.close();
    out += "]}";
    g_server->send(200, "application/json", out);
}

void handleDownload() {
    String path = g_server->arg("path");
    if (!safePath(path)) { g_server->send(400, "text/plain", "bad path"); return; }
    File f = SD.open(path);
    if (!f || f.isDirectory()) {
        if (f) f.close();
        g_server->send(404, "text/plain", "not found");
        return;
    }
    const int slash = path.lastIndexOf('/');
    const String name = slash >= 0 ? path.substring(slash + 1) : path;
    g_server->sendHeader("Content-Disposition", "attachment; filename=\"" + name + "\"");
    g_server->streamFile(f, "application/octet-stream");
    f.close();
}

void handleDelete() {
    String path = g_server->arg("path");
    if (!safePath(path) || path == "/") { g_server->send(400, "application/json", "{\"ok\":false}"); return; }
    const bool ok = removeRecursive(path);
    refreshInfo();
    g_server->send(ok ? 200 : 500, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

void handleFormat() {
    const bool ok = sdcard::eraseAll();
    refreshInfo();
    g_server->send(ok ? 200 : 500, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

void registerHandlers() {
    g_server->on("/", HTTP_GET, handleRoot);
    g_server->on("/api/list", HTTP_GET, handleList);
    g_server->on("/api/download", HTTP_GET, handleDownload);
    g_server->on("/api/delete", HTTP_POST, handleDelete);
    g_server->on("/api/format", HTTP_POST, handleFormat);
    g_server->onNotFound([] { g_server->send(404, "text/plain", "not found"); });
}

// Its stack is in PSRAM (see start()): such a task is deleted by another one, so at the end it waits.
void serverTask(void*) {
    while (g_run) {
        g_server->handleClient();
        delay(3);
    }
    g_server->stop();
    delete g_server;
    g_server = nullptr;
    g_taskDone = true;
    vTaskSuspend(nullptr);
}

}  // namespace

bool start() {
    if (g_active) return true;
    if (!sdcard::mounted() && !sdcard::mount()) return false;  // nothing to share without a card
    buildSsid();
    ensurePassword();
    refreshInfo();
    wifiradio::claim(&stop);
    WiFi.mode(WIFI_AP);  // the arbiter leaves it in station mode; the file server needs an AP
    delay(100);          // let the mode switch settle before configuring the AP
    WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
    if (!WiFi.softAP(g_ssid, g_pass, 1, 0, 4)) {  // channel 1, broadcast the SSID, up to 4 clients
        wifiradio::release(&stop);
        MLOGW("webshare", "softAP failed");
        return false;
    }
    delay(200);
    MLOGI("webshare", "softAP up: SSID \"%s\" ch1 IP %s", g_ssid, WiFi.softAPIP().toString().c_str());
    g_startMs = millis();
    g_lastClientMs = 0;
    g_everClient = false;
    g_server = new WebServer(80);
    registerHandlers();
    g_server->begin();
    g_run = true;
    g_active = true;
    g_taskDone = false;
    // The server task's 10 KB stack goes to PSRAM: with the access point up, the Wi-Fi driver leaves the S3
    // little internal RAM, and a page then stays loading for lack of it. The task only serves files from
    // the SD card, never writes the flash, so a stack in PSRAM is safe.
    if (xTaskCreatePinnedToCoreWithCaps(serverTask, "webshare", 10240, nullptr, 1, &g_task, 0, MALLOC_CAP_SPIRAM) !=
        pdPASS) {
        g_task = nullptr;
        g_run = false;
        delete g_server;
        g_server = nullptr;
        WiFi.softAPdisconnect(true);
        wifiradio::release(&stop);
        g_active = false;
        MLOGW("webshare", "could not start the server task");
        return false;
    }
    MLOGI("webshare", "AP \"%s\" up, file server at %s", g_ssid, kUrl);
    return true;
}

void stop() {
    if (!g_active) return;
    g_run = false;  // the task stops the server, frees it, then waits to be deleted
    for (int i = 0; i < 200 && !g_taskDone; ++i) delay(5);
    if (g_task != nullptr && g_taskDone) vTaskDeleteWithCaps(g_task);
    g_task = nullptr;
    WiFi.softAPdisconnect(true);
    wifiradio::release(&stop);
    g_active = false;
    MLOGI("webshare", "stopped");
}

bool active() { return g_active; }

const char* ssid() {
    buildSsid();
    return g_ssid;
}
const char* password() {
    ensurePassword();
    return g_pass;
}
const char* url() { return kUrl; }
int clients() { return g_active ? WiFi.softAPgetStationNum() : 0; }

// ---- console ----------------------------------------------------------------------------------

namespace {

void cmdWebshare(int argc, const char* const argv[], Output& out, void*) {
    if (argc >= 2 && equalsIgnoreCase(argv[1], "start")) {
        if (start()) out.printf("  AP \"%s\"  pass \"%s\"  -> %s\r\n", ssid(), password(), url());
        else out.println("  could not start (no SD card, or Wi-Fi busy)");
        return;
    }
    if (argc >= 2 && equalsIgnoreCase(argv[1], "stop")) {
        stop();
        out.println("  stopped");
        return;
    }
    if (active()) out.printf("  on: AP \"%s\"  pass \"%s\"  %s  (%d client%s)\r\n", ssid(), password(), url(),
                             clients(), clients() == 1 ? "" : "s");
    else out.printf("  off. 'webshare start' opens AP \"%s\" and the file server\r\n", ssid());
}

class WebshareTool : public Tool {
public:
    const char* id() const override { return "webshare"; }
    const char* title() const override { return "Web Browser"; }
    ToolCategory category() const override { return ToolCategory::Storage; }
    uint32_t requiredCaps() const override { return hal::CapSdCard | hal::CapWifi24; }

    void begin(CommandTable& commands) override {
        commands.add({"webshare", "[start|stop|status]",
                      "Share the SD card over Wi-Fi: opens an AP and a web file browser (list, "
                      "download, delete, format)",
                      cmdWebshare, this});
    }

    void loop() override { tick(); }  // auto-off after 5 min with no clients
};

}  // namespace

}  // namespace webshare

}  // namespace mantis

using mantis::webshare::WebshareTool;
MANTIS_TOOL(WebshareTool)
