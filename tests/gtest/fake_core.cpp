// 界面测试用的假核心：测试把它复制成 adrd_host / adrd_client 放进临时目录，由真实的 MainWindow / CoreProcess 拉起。
// 只照 docs/核心接口.md 和界面用到的命令行约定打印状态行，不含业务逻辑：
//   每次调用把参数追加进工作目录的 calls.txt；
//   --devices / --netdiag：原样打印工作目录的 devices.txt / netdiag.txt 后退出；--probe 地址,…：照真客户端只报问到的地址，
//         打印 probe.txt 里 addr= 是其中之一的行（没有 addr= 的行照打）后退出，有 probe.hold 时先等它被删掉；
//         --device-perm / --revoke：直接退出；
//   客户端（带 --host）：先报 handshake；有 totp.txt 而 --totp 的值和它不同时报 error=5、退出码 3；
//         有 reject.txt 时照它报（没连上的原因，比如对方不再信任这台设备的 error=2）、退出码 3；
//         有 hold.txt 时就停在这里等命令（后面的阶段由测试自己喂）；否则报 stream
//         （带 --socks5 / --forward 时先照 fwd.txt 报本机转发入口开没开起来）；
//         有 ended.txt 时接着照它报（会话中途结束的那一行 @ui error=14）、退出码 3，没有就等命令；
//   客户端（带 --connect 按号码连，或 --host … --by-number 按地址连、按号码认），顺序照真客户端（proto/client/client_session.c 的 known_or_password）：
//         --totp -：先于密码从 stdin 读一行当动态码，记进工作目录的 totp-stdin.txt（--totp 码 直接取值，旧写法）；
//         --password -：从 stdin 读一行当密码，记进工作目录的 stdin.txt；
//         known.txt 说对方记不记得这台设备：没有这个文件 = 不记得，trusted = 记得，revoked = 记得过、已经吊销，offline = 记得、可是对方不在线，
//         broken = 核心自己出了错，什么都不报、以 1 退出；
//         没给密码、对方也不记得：真客户端这时先问信令服务（password_precheck），不报阶段，以退出码 3 结束。
//         信令服务怎么答由 presence.txt 安排（照真客户端的原话写那一行 @ui error=…），没安排就是“收密码”：error=30；
//         之后报 lookup；offline 报 error=26；revoked 而没给密码报 error=29；给了密码、对方不记得、
//         有 password.txt 而密码和它不同报 error=20（有 wrong.txt 就改报它里面的那一行），密码过了、有 totp.txt 而 --totp 的值
//         和它不同报 error=5，都是退出码 3；否则报 stream，有 ended.txt 时接着照它报、退出码 3，没有就等命令；
//   主机：带 --capture idd 时报 need driver=vdisplay 后以 1 退出（真主机打不开虚拟屏驱动时就是这样，见 proto/host/host_vd.c）；
//         工作目录里有 noscreen.txt 时报 need screen=1 后以 1 退出（真主机在采不到屏幕的会话里就是这样，见 proto/host/host_capture.c）；
//         否则报 listening，带 --pair / --pair-temp 时再报配对码，带 --number / --password 时报号码 / 连接密码
//         （带 --password 时先报固定密码设没设：工作目录里有 fixed.txt 就是设着；再报临时密码的设置：temp.txt 里有 off 就是关着、
//         有 keep 就是用过以后不换，关着时报的密码是空的），然后等命令。
// 等命令时把收到的每条命令回显成一行日志，收到 stop 或管道关闭就退出；工作目录里有 nostop.txt 时照卡住的核心，
// 这两样都不理，等着被强行终止（没人终止的话 1 分钟后自己退出，免得测试出了错留下进程）。
// 会答复的命令（答复的格式照 proto/host/host_main.c）：
//   password new：另报一个新密码（临时密码关着时是空的）；password fixed 密码 / password fixed-clear：报 fixed set=1 / set=0；
//   password temp on|off|keep|rotate：照真主机的 temp_set 报 temp on= keep=，开关变了另报一个密码。没带 --password 起的报 error=off、
//   工作目录里有 temp-store.txt 时报 error=store，这两种时设置不变；
//   devices：把 devices.txt 里的设备一台一行报出来，再报 devices n=台数；
//   trust [设备号] / revoke 设备号 / device-perm 设备号 权限 / device-trust 设备号 <30|90|365|never> <0|1>：工作目录里有
//   trusted.txt / revoked.txt / device-perm.txt / device-trust.txt 就原样打印它
//   （测试用它安排答复，比如会话换了人时的 trusted ok=0 error=changed），没有就报 trusted ok=0 error=none（假主机没有会话）/
//   revoked ok=1 id=设备号前 8 位 / device-perm ok=1 / device-trust ok=1。
//   hotkeys ... / hotkeys default：回显命令，且主机侧按 hotkeys-busy.txt 报告 @ui hotkeys busy=。
//   devices.txt 里长期设备（temp=0）达 64 台或存在 pair-full.txt 时，--pair 报 @ui pair full=1 max=64 并以 2 退出。
//   whitelist query / clear / add <规则> / apply on|off：照真主机双缓冲暂存规则表与应答 @ui whitelist-item / @ui whitelist
//   （有 whitelist-query.txt 时照它报，有 whitelist-store.txt 时 apply 报 ok=0）。add 报 @ui whitelist add ok=1 n=暂存条数，
//   规则在 whitelist-reject.txt（一行一条）里时报 ok=0 error=syntax 且不进暂存。
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace {

bool has(int argc, char **argv, const char *option) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], option) == 0) return true;
    return false;
}

std::string valueOf(int argc, char **argv, const char *option) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], option) == 0) return argv[i + 1];
    return {};
}

void line(const std::string &text) { std::cout << text << '\n' << std::flush; }

int print(const char *file) {
    std::ifstream input(file, std::ios::binary);
    std::cout << input.rdbuf() << std::flush;
    return 0;
}

// 把 file 里以 prefix 开头的行逐行打印出来，返回打印了几行
int printLines(const char *file, const std::string &prefix) {
    std::ifstream input(file);
    std::string text;
    int count = 0;
    while (std::getline(input, text)) {
        if (text.compare(0, prefix.size(), prefix) == 0) {
            line(text);
            ++count;
        }
    }
    return count;
}

// --probe 地址,地址,…：probe.txt 里只打印问到的地址的那几行（真客户端一次最多问 16 个，问几个答几个）。
// 工作目录里有 probe.hold 时先等它被删掉（最多 10 秒）再答：测试拿它让一轮问停在半路上
int probe(int argc, char **argv) {
    constexpr int kHoldPolls = 1000;
    constexpr std::chrono::milliseconds kHoldPoll{10};
    std::error_code ignored;
    for (int poll = 0; poll < kHoldPolls && std::filesystem::exists("probe.hold", ignored); ++poll) {
        std::this_thread::sleep_for(kHoldPoll);
    }
    std::string wanted;
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--probe") == 0) wanted = ',' + std::string(argv[i + 1]) + ',';
    std::ifstream input("probe.txt");
    std::string text;
    while (std::getline(input, text)) {
        const size_t at = text.find(" addr=");
        const size_t end = at == std::string::npos ? at : text.find(' ', at + 6);
        if (at == std::string::npos || wanted.find(',' + text.substr(at + 6, end == std::string::npos ? end : end - at - 6) + ',') != std::string::npos)
            line(text);
    }
    return 0;
}

// 测试安排了答复（工作目录里的 file）就照它说，没有就说 fallback
void reply(const char *file, const std::string &fallback) {
    if (printLines(file, "@ui ") == 0) {
        line(fallback);
    }
}

bool startsWith(const std::string &text, const char *prefix) { return text.rfind(prefix, 0) == 0; }

// file 里有没有一行恰好等于 wanted
bool hasLine(const char *file, const std::string &wanted) {
    std::ifstream input(file);
    std::string text;
    while (std::getline(input, text)) {
        if (text == wanted) return true;
    }
    return false;
}

int countPermanentDevices() {
    int permCount = 0;
    std::ifstream devs("devices.txt");
    std::string devLine;
    while (std::getline(devs, devLine)) {
        if (devLine.find("@ui device ") == 0 && devLine.find(" temp=0") != std::string::npos) {
            ++permCount;
        }
    }
    return permCount;
}

std::string escapeUiValue(const std::string &value) {
    std::string out;
    out.reserve(value.size());
    for (const char ch : value) {
        if (ch == ' ') out += "\\s";
        else if (ch == '\n') out += "\\n";
        else if (ch == '\\') out += "\\\\";
        else out += ch;
    }
    return out;
}

// 假主机的连接密码：带没带 --password 起的，临时密码开不开、用过以后换不换、位数（真主机的 PR.pw、PR.temp_off、PR.temp_keep、PR.temp_len）
struct Passwords {
    bool on;
    bool temp;
    bool keep;
    int len = 8;
};

std::string tempLine(const Passwords &passwords) {
    return std::string("@ui temp on=") + (passwords.temp ? "1" : "0") + " keep=" + (passwords.keep ? "1" : "0") +
           " len=" + std::to_string(passwords.len);
}

// 真主机的 pw_new_code：临时密码关着时报的 code 是空的
std::string codeLine(const Passwords &passwords, const char *code) {
    return std::string("@ui password code=") + (passwords.temp ? code : "");
}

const char *codeForLength(int len, bool renew) {
    if (renew) {
        return len == 6 ? "876543" : len == 10 ? "8765432109" : "87654321";
    }
    return len == 6 ? "135724" : len == 10 ? "1357246890" : "13572468";
}

// password temp on|off|keep|rotate|6|8|10，照真主机的 temp_set：先认词，再看能不能改，改不了报原来的值和原因
void setTemp(Passwords &passwords, const std::string &what) {
    const bool onOff = what == "on" || what == "off";
    const bool lenChange = what == "6" || what == "8" || what == "10";
    if (!onOff && !lenChange && what != "keep" && what != "rotate") {
        return;
    }
    if (!passwords.on || std::ifstream("temp-store.txt").good()) {
        line(tempLine(passwords) + (passwords.on ? " error=store" : " error=off"));
        return;
    }
    const bool wasTemp = passwords.temp;
    const int wasLen = passwords.len;
    if (onOff) {
        passwords.temp = what == "on";
    } else if (lenChange) {
        passwords.len = std::stoi(what);
    } else {
        passwords.keep = what == "keep";
    }
    line(tempLine(passwords));
    if (passwords.temp != wasTemp || (passwords.temp && passwords.len != wasLen)) {
        line(codeLine(passwords, codeForLength(passwords.len, false)));
    }
}

// 客户端也在这里等命令：它不会收到密码的命令，passwords 给个“没开”就行
int serve(Passwords passwords = {false, true, false}, bool isHost = true) {
    constexpr std::size_t kShortId = 8;          // 真主机在 revoked 里只报设备号的前 8 位
    constexpr std::size_t kMaxWhitelist = 64;
    const std::string revoke = "revoke ";
    const std::string temp = "password temp ";
    const std::string wlAdd = "whitelist add ";
    bool wlOn = false;
    bool wlHasStaging = false;
    std::vector<std::string> wlCur, wlStaging;
    std::string command;
    while (std::getline(std::cin, command) && command != "stop") {
        line("command " + command);
        if (command == "password new" && passwords.on) {
            line(codeLine(passwords, codeForLength(passwords.len, true)));
        } else if (startsWith(command, temp.c_str())) {
            setTemp(passwords, command.substr(temp.size()));
        } else if (startsWith(command, "password fixed ")) {
            line("@ui fixed set=1");
        } else if (command == "password fixed-clear") {
            line("@ui fixed set=0");
        } else if (command == "devices") {
            line("@ui devices n=" + std::to_string(printLines("devices.txt", "@ui device ")));
        } else if (command == "trust" || startsWith(command, "trust ")) {
            reply("trusted.txt", "@ui trusted ok=0 error=none");
        } else if (startsWith(command, revoke.c_str())) {
            reply("revoked.txt", "@ui revoked ok=1 id=" + command.substr(revoke.size(), kShortId));
        } else if (startsWith(command, "device-perm ")) {
            reply("device-perm.txt", "@ui device-perm ok=1");
        } else if (startsWith(command, "device-trust ")) {
            reply("device-trust.txt", "@ui device-trust ok=1");
        } else if (startsWith(command, "perm +") || startsWith(command, "perm -")) {
            printLines("session-perm.txt", "@ui ");
        } else if (command == "totp-reset") {
            reply("totp-reset.txt", "@ui totp-reset ok=1");
        } else if (isHost && (command == "hotkeys" || startsWith(command, "hotkeys "))) {
            reply("hotkeys-busy.txt", "@ui hotkeys busy=");
        } else if (command == "lock-on-end on") {
            line("@ui lock_on_end on=1");
        } else if (command == "lock-on-end off") {
            line("@ui lock_on_end on=0");
        } else if (isHost && (command == "port-map on" || command == "port-map off")) {
            // 真主机：没带 --port-map-saved 的报 error=unmanaged；portmap.opt 存不下时开不了、关照样关（先报 error=store 再报关了）；
            // 开了先报 trying，关了报 off。portmap-mute.txt：收下不回，界面要靠测试塞进去的旧报告
            const bool on = command == "port-map on";
            if (std::ifstream("portmap-mute.txt").good()) {
            } else if (std::ifstream("portmap-unmanaged.txt").good()) {
                line("@ui portmap on=0 state=off error=unmanaged");
            } else if (std::ifstream("portmap-store-fail.txt").good()) {
                line("@ui portmap on=0 state=off error=store");
                if (!on) line("@ui portmap on=0 state=off");
            } else {
                line(on ? "@ui portmap on=1 state=trying" : "@ui portmap on=0 state=off");
            }
        } else if (command == "wol allow") {
            line("@ui wol-host on=1 pm_ok=" + std::string(std::ifstream("wol-pm-off.txt").good() ? "0" : "1"));
        } else if (command == "wol off") {
            line("@ui wol-host on=0 pm_ok=" + std::string(std::ifstream("wol-pm-off.txt").good() ? "0" : "1"));
        } else if (isHost && !std::ifstream("no-accept-cap.txt").good() &&
                   (command == "accept on" || command == "accept off")) {
            if (std::ifstream("accept-store.txt").good()) {
                line("@ui accept on=0 error=store");
            } else {
                line(command == "accept on" ? "@ui accept on=1" : "@ui accept on=0");
            }
        } else if (command == "whitelist query") {
            if (printLines("whitelist-query.txt", "@ui ") == 0) {
                for (const std::string &rule : wlCur) {
                    line("@ui whitelist-item rule=" + escapeUiValue(rule));
                }
                line(std::string("@ui whitelist on=") + (wlOn ? "1" : "0") + " n=" + std::to_string(wlCur.size()) + " ok=1");
            }
        } else if (command == "whitelist clear") {
            wlStaging.clear();
            wlHasStaging = true;
        } else if (startsWith(command, wlAdd.c_str())) {
            const std::string rule = command.substr(wlAdd.size());
            if (hasLine("whitelist-reject.txt", rule)) {
                line("@ui whitelist add ok=0 error=syntax");
            } else if (wlStaging.size() >= kMaxWhitelist) {
                line("@ui whitelist add ok=0 error=full");
            } else {
                wlStaging.push_back(rule);
                line("@ui whitelist add ok=1 n=" + std::to_string(wlStaging.size()));
            }
        } else if (command == "whitelist apply on" || command == "whitelist apply off") {
            if (std::ifstream("whitelist-store.txt").good()) {
                line(std::string("@ui whitelist on=") + (wlOn ? "1" : "0") + " n=" + std::to_string(wlCur.size()) + " ok=0");
            } else {
                wlOn = (command == "whitelist apply on");
                if (wlHasStaging) {
                    wlCur = wlStaging;
                    wlHasStaging = false;
                }
                line(std::string("@ui whitelist on=") + (wlOn ? "1" : "0") + " n=" + std::to_string(wlCur.size()) + " ok=1");
            }
        } else if (command == "history" || startsWith(command, "history ")) {
            std::size_t offset = 0;
            std::size_t limit = 200;
            if (startsWith(command, "history ")) {
                const std::string rest = command.substr(8);
                const std::size_t space = rest.find(' ');
                try {
                    offset = static_cast<std::size_t>(std::stoul(rest.substr(0, space)));
                    if (space != std::string::npos) {
                        limit = static_cast<std::size_t>(std::stoul(rest.substr(space + 1)));
                    }
                } catch (...) {
                    offset = 0;
                    limit = 200;
                }
                if (limit > 200) limit = 200;
            }
            std::ifstream input("history.txt");
            std::vector<std::string> rows;
            std::string entry;
            while (std::getline(input, entry)) {
                if (startsWith(entry, "@ui history ")) rows.push_back(entry);
            }
            const std::size_t begin = std::min(offset, rows.size());
            const std::size_t end = std::min(begin + limit, rows.size());
            for (std::size_t i = begin; i < end; ++i) {
                line(rows[i]);
            }
            line("@ui history-end n=" + std::to_string(end - begin) + " total=" + std::to_string(rows.size()));
        } else if (command == "history-clear") {
            std::error_code ignored;
            std::filesystem::remove("history.txt", ignored);
            line("@ui history-cleared ok=1");
        } else if (command == "pair open") {
            if (std::ifstream("pair-full.txt").good() || countPermanentDevices() >= 64) {
                line("@ui pair closed reason=full max=64");
            } else {
                line("@ui pair code=135792 ttl=600 temp=0");
            }
        } else if (command == "pair temp") {
            line("@ui pair code=246801 ttl=600 temp=1");
        } else if (command == "pair close") {
            line("@ui pair closed reason=closed");
        }
    }
    if (std::ifstream("nostop.txt").good()) {
        constexpr std::chrono::minutes kStuck{1};
        std::this_thread::sleep_for(kStuck);
    }
    return 0;
}

// --totp CODE 直接取值；--totp - 像真客户端那样先从 stdin 读一行（先于密码），记进 totp-stdin.txt
std::string totpArgument(int argc, char **argv) {
    std::string value = valueOf(argc, argv, "--totp");
    if (value == "-") {
        std::getline(std::cin, value);
        std::ofstream("totp-stdin.txt", std::ios::app) << value << '\n';
    }
    return value;
}

// 按号码连的客户端，见文件头
int connectByNumber(int argc, char **argv) {
    const std::string givenTotp = totpArgument(argc, argv);
    const bool typed = valueOf(argc, argv, "--password") == "-";
    std::string password;
    if (typed) {
        std::getline(std::cin, password);
        std::ofstream("stdin.txt", std::ios::app) << password << '\n';
    }
    if (printLines("proxy-error.txt", "@ui ") > 0) return 3;
    std::string known;
    std::ifstream("known.txt") >> known;
    if (known == "broken") {                     // 核心自己出了错（真客户端取不到数据目录时就是这样）：什么都不报，以 1 退出
        return 1;
    }
    if (!typed && known.empty()) {
        reply("presence.txt", "@ui error=30 text=Enter\\sthe\\sother\\scomputer's\\sconnection\\spassword");
        return 3;
    }
    line("@ui phase=lookup path=direct secure=1 reconnects=0");
    if (known == "offline") {
        line("@ui error=26 text=The\\sother\\scomputer\\sis\\soffline,\\sor\\sthe\\snumber\\sis\\swrong");
        return 3;
    }
    if (known == "revoked" && !typed) {
        line("@ui error=29 text=The\\sother\\scomputer\\sno\\slonger\\strusts\\sthis\\sdevice:\\senter\\sthe\\spassword");
        return 3;
    }
    std::string expected;
    std::getline(std::ifstream("password.txt"), expected);
    if (known != "trusted" && !expected.empty() && password != expected) {
        reply("wrong.txt", "@ui error=20 text=wrong\\spassword");
        return 3;
    }
    std::string code;
    std::ifstream("totp.txt") >> code;
    if (!code.empty() && givenTotp != code) {
        line("@ui error=5 text=totp\\srequired");
        return 3;
    }
    if (has(argc, argv, "--insecure-tls") && std::ifstream("tls-fallback.txt").good()) {
        line("@ui tls-fallback used=1 host=rv.example");
    }
    if (std::ifstream("hold.txt").good()) {
        return serve({false, true, false}, false);
    }
    if (has(argc, argv, "--ws")) {
        line("@ui phase=stream path=tcp ws=1 secure=1 reconnects=0");
    } else {
        line("@ui phase=stream path=relay secure=1 reconnects=0");
    }
    if (printLines("ended.txt", "@ui ") > 0) return 3;
    return serve({false, true, false}, false);
}

// 把这次调用的参数作为一行追加进 calls.txt。界面常常同时拉起两个假核心（起客户端的同时去问“最近”的在线状态），
// 而 MSVC 的追加写是“先移到文件尾、再写”，不是一步：两个进程同时写，后写的会盖掉先写的那一行的开头。
// 所以先占一个锁目录（建目录是原子的）再写；占不到（上一个进程没来得及删就没了）等够了照写，顺手把它清掉
void recordCall(int argc, char **argv) {
    constexpr int kLockAttempts = 400;
    constexpr std::chrono::milliseconds kLockWait{5};
    std::string call;
    for (int i = 1; i < argc; ++i) {
        call += i > 1 ? " " : "";
        call += argv[i];
    }
    std::error_code ignored;
    for (int attempt = 0; attempt < kLockAttempts && !std::filesystem::create_directory("calls.lock", ignored); ++attempt) {
        std::this_thread::sleep_for(kLockWait);
    }
    std::ofstream("calls.txt", std::ios::app) << call << '\n';
    std::filesystem::remove("calls.lock", ignored);
}

int run(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--stage-service-secrets") == 0) {
            std::string fromDir, stageDir;
            for (int j = 1; j + 1 < argc; ++j) {
                if (std::strcmp(argv[j], "--from-dir") == 0) fromDir = argv[++j];
                else if (std::strcmp(argv[j], "--stage-dir") == 0) stageDir = argv[++j];
            }
            if (stageDir.empty() && !fromDir.empty()) {
                stageDir = (std::filesystem::path(fromDir) / ".svc_stage").string();
            }
            if (!stageDir.empty()) {
                std::error_code ec;
                std::filesystem::create_directories(stageDir, ec);
                std::ofstream(std::filesystem::path(stageDir) / "staged") << "ok\n";
            }
            return 0;
        }
    }
    recordCall(argc, argv);
    if (argc >= 2 && std::strcmp(argv[1], "check") == 0) {
        std::ifstream input("update-check.txt");
        if (input.good()) {
            std::string entry;
            while (std::getline(input, entry)) {
                if (!entry.empty()) line(entry);
            }
        } else {
            line("latest 0.1.0");
        }
        int code = 0;
        std::ifstream exitFile("update-check-exit.txt");
        if (exitFile.good()) exitFile >> code;
        return code;
    }
    if (argc >= 2 && std::strcmp(argv[1], "stage") == 0) {
        std::ifstream input("update-stage.txt");
        if (input.good()) {
            std::string entry;
            while (std::getline(input, entry)) {
                if (!entry.empty()) line(entry);
            }
        }
        std::error_code ignored;
        for (int poll = 0; poll < 1000 && std::filesystem::exists("update-stage.hold", ignored); ++poll) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        int code = 0;
        std::ifstream exitFile("update-stage-exit.txt");
        if (exitFile.good()) exitFile >> code;
        if (code != 0) return code;
        std::string ver;
        std::ifstream verFile("update-stage-version.txt");
        if (verFile.good()) std::getline(verFile, ver);
        if (ver.empty()) ver = "1.5.0";
        line("progress 100 1000 1000");
        line("staged " + ver);
        return 0;
    }
    if (argc >= 2 && std::strcmp(argv[1], "apply") == 0) {
        int code = 0;
        std::ifstream exitFile("update-apply-exit.txt");
        if (exitFile.good()) exitFile >> code;
        return code;
    }
    if (has(argc, argv, "--devices")) return print("devices.txt");
    if (has(argc, argv, "--netdiag")) return print("netdiag.txt");
    if (has(argc, argv, "--totp-reset")) {
        reply("totp-reset.txt", "@ui totp-reset ok=1");
        return std::ifstream("totp-reset-fail.txt").good() ? 1 : 0;
    }
    if (const std::string dir = valueOf(argc, argv, "--proxy-secret-set"); !dir.empty()) {
        std::string secret;
        std::getline(std::cin, secret);
        if (!secret.empty() && secret.back() == '\r') secret.pop_back();
        std::ofstream("stdin.txt", std::ios::app) << secret << '\n';
        if (secret.size() > 255) {
            line("@ui proxy-secret set=0 error=range");
            return 2;
        }
        if (std::ifstream("proxy-secret-store.txt").good()) {
            line("@ui proxy-secret set=0 error=store");
            return 1;
        }
        const std::filesystem::path store = std::filesystem::path(dir) / "proxy.dpapi";
        std::error_code ec;
        if (secret.empty()) {
            std::filesystem::remove(store, ec);
            line("@ui proxy-secret set=0");
            return 0;
        }
        std::filesystem::create_directories(dir, ec);
        std::ofstream out(store, std::ios::binary | std::ios::trunc);
        if (!out.good()) {
            line("@ui proxy-secret set=0 error=store");
            return 1;
        }
        out << "ADPX1:" << secret;
        if (!out.good()) {
            line("@ui proxy-secret set=0 error=store");
            return 1;
        }
        line("@ui proxy-secret set=1");
        return 0;
    }
    if (const std::string dir = valueOf(argc, argv, "--proxy-secret-status"); !dir.empty()) {
        if (std::ifstream("proxy-secret-store.txt").good()) {
            line("@ui proxy-secret set=0 error=store");
            return 0;
        }
        const std::filesystem::path store = std::filesystem::path(dir) / "proxy.dpapi";
        std::error_code ec;
        const bool exists = std::filesystem::exists(store, ec) && !ec;
        line(exists ? "@ui proxy-secret set=1" : "@ui proxy-secret set=0");
        return 0;
    }
    if (const std::string dir = valueOf(argc, argv, "--psk-import"); !dir.empty()) {
        std::string pskHex;
        std::getline(std::cin, pskHex);
        if (!pskHex.empty() && pskHex.back() == '\r') pskHex.pop_back();
        const std::filesystem::path store = std::filesystem::path(dir) / "psk.dpapi";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        std::ofstream out(store, std::ios::binary | std::ios::trunc);
        if (!out.good()) return 1;
        out << "ADPSK1:" << pskHex;
        if (!out.good()) return 1;
        line("@ui psk set=1");
        return 0;
    }
    if (const std::string dir = valueOf(argc, argv, "--psk-show"); !dir.empty()) {
        const std::filesystem::path store = std::filesystem::path(dir) / "psk.dpapi";
        std::ifstream in(store, std::ios::binary);
        if (!in.good()) {
            line("@ui psk set=0");
            return 0;
        }
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const std::string prefix = "ADPSK1:";
        const std::string hex = content.rfind(prefix, 0) == 0 ? content.substr(prefix.size()) : content;
        line(std::string("@ui psk set=1 key=") + hex);
        return 0;
    }
    if (has(argc, argv, "--totp-setup")) {
        if (std::ifstream("totp-fail.txt").good()) return 1;
        const std::string store = valueOf(argc, argv, "--totp-store");
        if (!store.empty()) {
            std::string content = "fake-totp-secret\n";
            std::ifstream custom("totp-store-content.txt", std::ios::binary);
            if (custom.good()) {
                content.assign(std::istreambuf_iterator<char>(custom), std::istreambuf_iterator<char>());
            }
            std::ofstream out(store, std::ios::binary | std::ios::trunc);
            if (!out.good()) return 1;
            out.write(content.data(), static_cast<std::streamsize>(content.size()));
            if (!out.good()) return 1;
        }
        line("TOTP-URI otpauth://totp/AshDesk:TestHost?secret=JBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXP&issuer=AshDesk");
        return 0;
    }
    if (has(argc, argv, "--identity-export") || has(argc, argv, "--identity-import")) {
        std::string passphrase;
        std::getline(std::cin, passphrase);
        std::ofstream("stdin.txt", std::ios::app) << passphrase << '\n';
        std::string expected;
        std::ifstream passFile("identity-pass.txt");
        if (passFile.good()) {
            std::getline(passFile, expected);
            if (passphrase != expected) {
                reply("identity-err.txt", "@ui identity ok=0 text=口令不对，或者文件被改过");
                return 1;
            }
        }
        line("@ui identity ok=1 n=3");
        return 0;
    }
    if (has(argc, argv, "--probe")) {
        return probe(argc, argv);
    }
    if (has(argc, argv, "--wol-forget")) {
        if (std::filesystem::exists("wol-forget-fail.txt")) {
            line("@ui wol-forget ok=0");
            return 1;
        }
        line("@ui wol-forget ok=1");
        return 0;
    }
    if (has(argc, argv, "--wake")) {
        if (printLines("wake.txt", "@ui ") == 0) {
            line("@ui wol ok=1 local=1 relay=0 status=dispatched");
        }
        return 0;
    }
    if (has(argc, argv, "--lan-scan")) {
        printLines("lan.txt", "@ui ");
        return 0;
    }
    if (has(argc, argv, "--lan-list")) {
        std::error_code ignored;
        const char *source = std::filesystem::exists("lan-list.txt", ignored) ? "lan-list.txt" : "lan.txt";
        if (has(argc, argv, "--ui-control")) {
            printLines(source, "@ui ");
            return 0;
        }
        return print(source);
    }
    if (has(argc, argv, "--host") && has(argc, argv, "--pair")) {
        std::string pairCode = valueOf(argc, argv, "--pair");
        if (pairCode == "-") {
            std::getline(std::cin, pairCode);
        }
        const std::string givenTotp = totpArgument(argc, argv);
        if (printLines("pair-client.txt", "@ui ") > 0) {
            return 0;
        }
        const std::string hostIp = valueOf(argc, argv, "--host");
        const std::string hostPort = valueOf(argc, argv, "--port");
        const std::string addr = (hostIp.find(':') != std::string::npos ? "[" + hostIp + "]" : hostIp) + ":" +
                                 (hostPort.empty() ? "44100" : hostPort);
        std::string expectedCode = "135792";
        {
            std::ifstream f("pair-code.txt");
            if (f.good()) std::getline(f, expectedCode);
        }
        if (std::ifstream("pair-replaced.txt").good()) {
            line("@ui pair-client ok=0 error=replaced");
            return 3;
        }
        if (pairCode != expectedCode) {
            line("@ui pair-client ok=0 error=wrong-code");
            return 3;
        }
        std::string expectedTotp;
        std::ifstream("totp.txt") >> expectedTotp;
        if (!expectedTotp.empty() && givenTotp != expectedTotp) {
            line(givenTotp.empty() ? "@ui pair-client ok=0 error=totp-required" : "@ui pair-client ok=0 error=totp-wrong");
            return 3;
        }
        std::string peerName;
        {
            std::ifstream f("pair-name.txt");
            if (f.good()) std::getline(f, peerName);
        }
        if (peerName.empty()) peerName = "STUDIO-PC";
        line("@ui pair-client ok=1 name=" + escapeUiValue(peerName) + " addr=" + addr +
             " id=00112233445566778899aabbccddeeff temp=0");
        return 0;
    }
    if (has(argc, argv, "--device-perm") || has(argc, argv, "--revoke")) return 0;
    if (has(argc, argv, "--device-trust")) {
        reply("device-trust.txt", "@ui device-trust ok=1");
        return std::ifstream("device-trust-fail.txt").good() ? 1 : 0;
    }
    // 按地址连、按号码认（--host … --by-number）：真客户端拿到号码以后同按号码连，这里不分
    if (has(argc, argv, "--host") && has(argc, argv, "--by-number")) {
        std::string resolvedHost, resolvedKey;
        std::ifstream resolved("resolved-target.txt");
        if (resolved >> resolvedHost >> resolvedKey && resolvedHost == valueOf(argc, argv, "--host")) {
            line("@ui session-target key=" + resolvedKey);
            return 0;
        }
        return connectByNumber(argc, argv);
    }
    if (has(argc, argv, "--host")) {
        std::string expected;
        std::ifstream("totp.txt") >> expected;
        const std::string givenTotp = totpArgument(argc, argv);
        line("@ui phase=handshake path=direct secure=1 reconnects=0");
        if (!expected.empty() && givenTotp != expected) {
            line("@ui error=5 text=totp\\srequired");
            return 3;
        }
        if (printLines("reject.txt", "@ui ") > 0) return 3;
        if (std::ifstream("hold.txt").good()) {
            return serve({false, true, false}, false);
        }
        // 真客户端收到 STREAM_START 就开本机的转发入口、报 @ui fwd，推流阶段那一行要等下一次状态上报（最多 500 ms）
        if (has(argc, argv, "--socks5") || has(argc, argv, "--forward")) printLines("fwd.txt", "@ui ");
        line("@ui phase=stream path=direct secure=1 reconnects=0");
        if (printLines("ended.txt", "@ui ") > 0) return 3;
        return serve({false, true, false}, false);
    }
    if (has(argc, argv, "--connect")) {
        return connectByNumber(argc, argv);
    }
    if (valueOf(argc, argv, "--capture") == "idd" || std::ifstream("need-vdisplay.txt").good()) {
        line("@ui need driver=vdisplay");
        return 1;
    }
    if (std::ifstream("noscreen.txt").good()) {
        line("@ui need screen=1");
        return 1;
    }
    line("@ui phase=listening");
    if (!std::ifstream("no-accept-cap.txt").good()) {
        line(std::ifstream("accept-off.txt").good() ? "@ui accept on=0" : "@ui accept on=1");
    }
    if (has(argc, argv, "--number")) {
        line("@ui number id=123456789");
    }
    Passwords passwords{has(argc, argv, "--password"), true, false, 8};
    if (passwords.on) {
        // 真主机启动时的顺序：固定密码设没设、临时密码的设置（存在主机上，重启照旧）、这次的临时密码
        std::string words;
        std::getline(std::ifstream("temp.txt"), words);
        passwords.temp = words.find("off") == std::string::npos;
        passwords.keep = words.find("keep") != std::string::npos;
        passwords.len = words.find("len10") != std::string::npos ? 10 : words.find("len6") != std::string::npos ? 6 : 8;
        line(std::ifstream("fixed.txt").good() ? "@ui fixed set=1" : "@ui fixed set=0");
        line(tempLine(passwords));
        line(codeLine(passwords, passwords.len == 6 ? "123456" : passwords.len == 10 ? "1234567890" : "12345678"));
    }
    if (has(argc, argv, "--pair")) {
        if (std::ifstream("pair-full.txt").good() || countPermanentDevices() >= 64) {
            line("@ui pair full=1 max=64");
            return 2;
        }
        line("@ui pair code=135792 ttl=600 temp=0");
    }
    if (has(argc, argv, "--pair-temp")) line("@ui pair code=246801 ttl=600 temp=1");
    if (has(argc, argv, "--lock-on-end")) line("@ui lock_on_end on=1");
    printLines("hotkeys-busy.txt", "@ui ");
    return serve(passwords, true);
}

} // namespace

int main(int argc, char **argv) {
    try {
        return run(argc, argv);
    } catch (...) {
        return 70;
    }
}
