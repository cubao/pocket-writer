#include "hotspot.h"

#include <WiFi.h>
#include <esp_random.h>

namespace writer {
namespace {
std::string randomCode(size_t length) {
  static constexpr char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  static_assert(sizeof(alphabet) == 33);
  std::string code(length, ' ');
  for (char& c : code) c = alphabet[esp_random() & 31];
  return code;
}
}  // namespace

bool Hotspot::begin() {
  // Follow CrossPointWebServerActivity's AP start order. No router settings,
  // DNS, mDNS or internet connection. Never write credentials to NVS.
  WiFi.persistent(false);
  if (!WiFi.mode(WIFI_AP)) return false;
  delay(100);
  ssid_ = "Writer-X4-" + randomCode(4);
  password_ = randomCode(12);
  token_ = randomCode(10);
  if (!WiFi.softAP(ssid_.c_str(), password_.c_str(), 1, false, 1)) return false;
  delay(100);
  auto ip = WiFi.softAPIP();
  if (!static_cast<uint32_t>(ip)) return false;
  url_ = "http://" + std::string(ip.toString().c_str()) + "/";
  shown_ = 0;
  connected_ = false;
  lastPaint_ = millis();
  return server_.start(80, token_, lastPaint_);
}

bool Hotspot::poll(uint32_t now) {
  server_.poll(now);
  if (now - lastPaint_ < 1500) return false;
  lastPaint_ = now;
  const bool linked = WiFi.softAPgetStationNum() > 0;
  const size_t count = server_.downloads() + server_.uploads();
  if (connected_ == linked && shown_ == count) return false;
  connected_ = linked;
  shown_ = count;
  return true;
}

bool Hotspot::end() {
  server_.stop();
  password_.clear();
  token_.clear();
  if (WiFi.getMode() != WIFI_OFF) WiFi.softAPdisconnect(true);
  return WiFi.mode(WIFI_OFF) && WiFi.getMode() == WIFI_OFF;
}

void Hotspot::draw(Screen& s) const {
  s.begin("Wi-Fi 同步", connected_ ? "已连接" : "等待连接");
  s.row(0, "1  手机或电脑连接以下热点，选择保持连接");
  s.row(2, "   热点名称    " + ssid_);
  s.row(3, "   热点密码    " + password_);
  s.row(5, "2  在浏览器中打开下方地址，输入同步码");
  s.row(7, "   访问地址    " + url_);
  s.row(8, "   同步码      " + token_, true);
  s.row(10, "   已读取 " + std::to_string(server_.downloads()) + " 篇    已上传 " +
                std::to_string(server_.uploads()) + " 篇");
  s.footer("文稿已保存，蓝牙已暂停，10 分钟无操作会自动退出", "传输结束后按机身返回键继续写作");
}
}  // namespace writer
