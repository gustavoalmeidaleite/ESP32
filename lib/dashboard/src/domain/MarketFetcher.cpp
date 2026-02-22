#include "dashboard/domain/MarketFetcher.h"

#include <ArduinoJson.h>
#include <WiFi.h>

namespace dashboard::domain {

bool MarketFetcher::fetchYahooSpark(const String &symbols, const String &range, const String &interval,
                                    String &payload, String &errOut) {
  String ts = String(millis() / 1000);
  String q1 = "https://query1.finance.yahoo.com/v7/finance/spark?symbols=" + symbols + "&range=" + range +
              "&interval=" + interval + "&t=" + ts;
  if (http_.getJson(q1, payload, errOut)) return true;

  String err1 = errOut;
  String q2 = "https://query2.finance.yahoo.com/v7/finance/spark?symbols=" + symbols + "&range=" + range +
              "&interval=" + interval + "&t=" + ts;
  if (http_.getJson(q2, payload, errOut)) return true;

  errOut = "YF q1:" + err1 + " | q2:" + errOut;
  return false;
}

bool MarketFetcher::fetchFxAndBtc(float &outUsdBrl, float &outBtcUsd, String &errOut) {
  {
    String payload;
    if (!http_.getJson("https://economia.awesomeapi.com.br/json/last/USD-BRL", payload, errOut)) {
      errOut = "FX: " + errOut;
      return false;
    }
    JsonDocument doc;
    if (deserializeJson(doc, payload)) {
      errOut = "FX parse";
      store_.recordFailure(dashboard::FAIL_PARSE, "FX parse");
      return false;
    }
    const char *bid = doc["USDBRL"]["bid"] | "";
    outUsdBrl = String(bid).toFloat();
    if (outUsdBrl <= 0.0f) {
      errOut = "FX invalido";
      return false;
    }
  }

  {
    String payload;
    if (!http_.getJson("https://api.binance.com/api/v3/ticker/price?symbol=BTCUSDT", payload, errOut)) {
      errOut = "BTC: " + errOut;
      return false;
    }
    JsonDocument doc;
    if (deserializeJson(doc, payload)) {
      errOut = "BTC parse";
      store_.recordFailure(dashboard::FAIL_PARSE, "BTC parse");
      return false;
    }
    const char *px = doc["price"] | "";
    outBtcUsd = String(px).toFloat();
    if (outBtcUsd <= 0.0f) {
      errOut = "BTC invalido";
      return false;
    }
  }

  return true;
}

bool MarketFetcher::fetchIndices(float &outIbov, float &outSp500, float &outVix, float &outGold,
                                 String &errOut) {
  String payload;
  if (!fetchYahooSpark("%5EBVSP,%5EGSPC,%5EVIX,GC%3DF", "1d", "1m", payload, errOut)) {
    errOut = "IDX: " + errOut;
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    errOut = "IDX parse";
    store_.recordFailure(dashboard::FAIL_PARSE, "IDX parse");
    return false;
  }

  outIbov = NAN;
  outSp500 = NAN;
  outVix = NAN;
  outGold = NAN;

  JsonArray result = doc["spark"]["result"].as<JsonArray>();
  for (JsonObject item : result) {
    const char *sym = item["symbol"] | "";
    float p = item["response"][0]["meta"]["regularMarketPrice"] | NAN;
    if (strcmp(sym, "^BVSP") == 0) outIbov = p;
    if (strcmp(sym, "^GSPC") == 0) outSp500 = p;
    if (strcmp(sym, "^VIX") == 0) outVix = p;
    if (strcmp(sym, "GC=F") == 0) outGold = p;
  }

  if (isnan(outIbov) || isnan(outSp500) || isnan(outVix) || isnan(outGold)) {
    errOut = "IDX incompleto";
    return false;
  }
  return true;
}

bool MarketFetcher::fetchBtc24hSeries(const char *symbol, float *outArr, int &outCount, String &errOut) {
  String payload;
  String url =
      "https://api.binance.com/api/v3/klines?symbol=" + String(symbol) + "&interval=1h&limit=24";
  if (!http_.getJson(url, payload, errOut)) {
    errOut = String(symbol) + ": " + errOut;
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    errOut = String(symbol) + ": parse";
    store_.recordFailure(dashboard::FAIL_PARSE, String(symbol) + " parse");
    return false;
  }

  JsonArray arr = doc.as<JsonArray>();
  int n = 0;
  for (JsonVariant v : arr) {
    if (!v.is<JsonArray>()) continue;
    const char *closePx = v[4] | "";
    float px = String(closePx).toFloat();
    if (px > 0.0f && n < 24) outArr[n++] = px;
  }

  if (n < 2) {
    errOut = String(symbol) + ": sem serie";
    return false;
  }
  outCount = n;
  return true;
}

bool MarketFetcher::parseSparkSeries(const String &payload, const char *symbol, float *outArr,
                                     int &outCount) {
  JsonDocument doc;
  if (deserializeJson(doc, payload)) return false;

  JsonArray result = doc["spark"]["result"].as<JsonArray>();
  for (JsonObject item : result) {
    const char *sym = item["symbol"] | "";
    if (strcmp(sym, symbol) != 0) continue;
    JsonArray close = item["response"][0]["indicators"]["quote"][0]["close"].as<JsonArray>();
    int n = 0;
    for (JsonVariant v : close) {
      float p = v | NAN;
      if (!isnan(p) && p > 0.0f && n < 24) outArr[n++] = p;
    }
    outCount = n;
    return n >= 2;
  }
  return false;
}

bool MarketFetcher::fetchCurrent() {
  if (WiFi.status() != WL_CONNECTED) return false;

  String err;
  bool any = false;

  dashboard::MarketData next = store_.market();

  float fUsdBrl = NAN, fBtcUsd = NAN;
  if (fetchFxAndBtc(fUsdBrl, fBtcUsd, err)) {
    next.usdBrl = fUsdBrl;
    next.btcUsd = fBtcUsd;
    if (!isnan(next.usdBrl) && !isnan(next.btcUsd)) next.btcBrl = next.btcUsd * next.usdBrl;
    any = true;
  }

  float fIbov = NAN, fSp500 = NAN, fVix = NAN, fGold = NAN;
  if (fetchIndices(fIbov, fSp500, fVix, fGold, err)) {
    next.ibov = fIbov;
    next.sp500 = fSp500;
    next.vix = fVix;
    next.gold = fGold;
    any = true;
  }

  if (any) {
    next.lastSuccessMs = millis();
    store_.setMarket(next);
    return true;
  }

  return false;
}

void MarketFetcher::refresh24hSeries() {
  if (WiFi.status() != WL_CONNECTED) return;

  String err;
  int n = 0;
  float tmp[24];

  if (fetchBtc24hSeries("BTCUSDT", tmp, n, err)) {
    store_.setSeries(dashboard::CHART_BTC_USD, tmp, n);
  }

  if (fetchBtc24hSeries("BTCBRL", tmp, n, err)) {
    store_.setSeries(dashboard::CHART_BTC_BRL, tmp, n);
  }

  String payload;
  if (!fetchYahooSpark("BRL%3DX,%5EBVSP,%5EGSPC,%5EVIX,GC%3DF", "1d", "1h", payload, err)) return;

  if (parseSparkSeries(payload, "BRL=X", tmp, n)) {
    store_.setSeries(dashboard::CHART_USD_BRL, tmp, n);
  }
  if (parseSparkSeries(payload, "^BVSP", tmp, n)) {
    store_.setSeries(dashboard::CHART_IBOV, tmp, n);
  }
  if (parseSparkSeries(payload, "^GSPC", tmp, n)) {
    store_.setSeries(dashboard::CHART_SP500, tmp, n);
  }
  if (parseSparkSeries(payload, "^VIX", tmp, n)) {
    store_.setSeries(dashboard::CHART_VIX, tmp, n);
  }
  if (parseSparkSeries(payload, "GC=F", tmp, n)) {
    store_.setSeries(dashboard::CHART_GOLD, tmp, n);
  }
}

}  // namespace dashboard::domain

