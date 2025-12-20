#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <epd2in13.h>
#include <epdif.h>
#include <epdpaint.h>
#include <fonts.h>
#include <SPI.h>
#include "env_config.h"
#include "weatherforecast.h"
#include "restartcounter.h"

#define DEBUG  0 // Set to 1 to turn on debug serial output
#include "dbg.h"
Dbg dbg;

enum Color
{
  Black = 0,
  White = 1
};

const char *monthNames[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

unsigned char rgbPaint[16 * 250];

int MonthStringToIndex(char *pch)
{
  for (int i=0; i<12; i++)
  {
    if (0 == strcmp(monthNames[i], pch))
    {
      return i+1;
    }
  }
  return -1;
}

bool ConnectToWiFi(void)
{
  const char *ssid = CONFIG_SSID;
  const char *password = CONFIG_PASSWORD;
  int count = 0;

  dbg.print("connecting to ");
  dbg.println(ssid);
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED)
  {
    delay(250);
    dbg.print(".");
    if (++count > 60)
      return false;
  }
  dbg.println("\nWiFi connected");
  return true;
}


void ConnectToNoaa(
    WiFiClientSecure &client,
    int &hour,
    int &minute)
{
  const char *host = "api.tidesandcurrents.noaa.gov";
  const int httpsPort = 443;
  static const char noaa_rootCA_cert[] PROGMEM =
      "-----BEGIN CERTIFICATE-----\n"
      "MIIDjjCCAnagAwIBAgIQAzrx5qcRqaC7KGSxHQn65TANBgkqhkiG9w0BAQsFADBh\n"
      "MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3\n"
      "d3cuZGlnaWNlcnQuY29tMSAwHgYDVQQDExdEaWdpQ2VydCBHbG9iYWwgUm9vdCBH\n"
      "MjAeFw0xMzA4MDExMjAwMDBaFw0zODAxMTUxMjAwMDBaMGExCzAJBgNVBAYTAlVT\n"
      "MRUwEwYDVQQKEwxEaWdpQ2VydCBJbmMxGTAXBgNVBAsTEHd3dy5kaWdpY2VydC5j\n"
      "b20xIDAeBgNVBAMTF0RpZ2lDZXJ0IEdsb2JhbCBSb290IEcyMIIBIjANBgkqhkiG\n"
      "9w0BAQEFAAOCAQ8AMIIBCgKCAQEAuzfNNNx7a8myaJCtSnX/RrohCgiN9RlUyfuI\n"
      "2/Ou8jqJkTx65qsGGmvPrC3oXgkkRLpimn7Wo6h+4FR1IAWsULecYxpsMNzaHxmx\n"
      "1x7e/dfgy5SDN67sH0NO3Xss0r0upS/kqbitOtSZpLYl6ZtrAGCSYP9PIUkY92eQ\n"
      "q2EGnI/yuum06ZIya7XzV+hdG82MHauVBJVJ8zUtluNJbd134/tJS7SsVQepj5Wz\n"
      "tCO7TG1F8PapspUwtP1MVYwnSlcUfIKdzXOS0xZKBgyMUNGPHgm+F6HmIcr9g+UQ\n"
      "vIOlCsRnKPZzFBQ9RnbDhxSJITRNrw9FDKZJobq7nMWxM4MphQIDAQABo0IwQDAP\n"
      "BgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIBhjAdBgNVHQ4EFgQUTiJUIBiV\n"
      "5uNu5g/6+rkS7QYXjzkwDQYJKoZIhvcNAQELBQADggEBAGBnKJRvDkhj6zHd6mcY\n"
      "1Yl9PMWLSn/pvtsrF9+wX3N3KjITOYFnQoQj8kVnNeyIv/iPsGEMNKSuIEyExtv4\n"
      "NeF22d+mQrvHRAiGfzZ0JFrabA0UWTW98kndth/Jsw1HKj2ZL7tcu7XUIOGZX1NG\n"
      "Fdtom/DzMNU+MeKNhJ7jitralj41E6Vf8PlwUHBHQRFXGU7Aj64GxJUTFy8bJZ91\n"
      "8rGOmaFvE7FBcf6IKshPECBV1/MUReXgRPTqh5Uykw7+U0b6LJ3/iyK5S9kJRaTe\n"
      "pLiaWN0bfVKfjllDiIGknibVb63dDcY3fe0Dkhvld1927jyNxF1WW6LZZm6zNTfl\n"
      "MrY=\n"
      "-----END CERTIFICATE-----\n";

  const int CCH = 2048;
  char rgch[CCH], rgchMonth[4];
  int day, month, year;

  client.setCACert(noaa_rootCA_cert);

  if (!client.connect(host, httpsPort))
  {
    dbg.println("ConnectToNoaa failed");
    return;
  }

  const char url[] = "/api/prod/datagetter?product=predictions&application=Custom&date=today&datum=MLLW&station=" CONFIG_NOAA_STATION "&time_zone=lst_ldt&units=english&interval=hilo&format=csv";

  client.print(String("GET ") + url + " HTTP/1.1\r\n" + "Host: " + host + "\r\n" + "User-Agent: " CONFIG_USER_AGENT "\r\n" + "Connection: close\r\n\r\n");

  while (client.connected())
  {
    client.readBytesUntil('\n', rgch, CCH);
    if (0 == strncmp(rgch, "Date:", 5))
    {
      // Get current time from HTTP header
      sscanf(rgch, "Date: %*s %u %s %u %u:%u", &day, rgchMonth, &year, &hour, &minute); 
      month = MonthStringToIndex(rgchMonth);
      hour += CONFIG_OFFSET_FROM_UTC;
      hour = (hour + 24) % 24;
    }
  }

  // Now do the real read
  if (!client.connect(host, httpsPort))
  {
    dbg.println("connection 2 failed");
    return;
  }
  
  sprintf(rgch, "/api/prod/datagetter?product=predictions&application=Custom&begin_date=%u-%02u-%02u&range=48&datum=MLLW&station=" CONFIG_NOAA_STATION "&time_zone=lst_ldt&units=english&interval=hilo&format=csv",
		      year, month, day);
  
  client.print(String("GET ") + rgch + " HTTP/1.1\r\n" +
               "Host: " + host + "\r\n" +
               "User-Agent: " CONFIG_USER_AGENT "\r\n" +
               "Connection: close\r\n\r\n");

  while (client.connected())
  {
    size_t cch = client.readBytesUntil('\n', rgch, CCH);
    
    if (rgch[0] == '\r')
    {
      // A blank line indicates the end of the HTTP headers
      break;
    }
  }

  // Skip "Date Time, Prediction, Type" column headers
  String sHeader = client.readStringUntil('\n');
}


void DrawCentered(
    Paint &paint,
    int y,
    const char *rgch,
    sFONT &font)
{
  paint.DrawStringAt((paint.GetWidth() - font.Width * strlen(rgch)) / 2, y, rgch, &font, Color::Black);
  //dbg.printf("Draw: %s\n", rgch);
}


void setup()
{
  WiFiClientSecure client;
  #if CONFIG_EPAPER
  Epd epd;
  #endif
  Paint paint(rgbPaint, 122, 250);
  // Store a value in nonvolatile storage indicating how many TPL5110-induced
  // wakeups should happen before we fetch new data.
  RestartCounter restartcounter;

  // the current time as returned from the HTTP header
  int hourCurrent, minuteCurrent;
  int hourBest = 12;
  int dayPrevious = 0;
  const int X_MARGIN = 2;
  int y = 5;
  sFONT &fontBig = Font20;
  sFONT &fontSmall = Font12;
  const size_t CCH = 64;
  char rgch[CCH];
  bool fToday = true;

  btStop(); // Turn off Bluetooth to save power

  int32_t restartsRemaining = restartcounter.Get();
  restartsRemaining--; // We just restarted, so decrement the count
  #if CONFIG_REFRESH_ON_EVERY_BOOT
  restartsRemaining = 0; // Always pull new data from the internet on every boot
  #endif

  dbg.println(restartsRemaining);
  if (restartsRemaining > 0)
  {
    // Do nothing except remember the count.
    restartcounter.Set(restartsRemaining);
  }
  else
  {
    // The number of restarts we were waiting for has now happenned,
    // so fetch new data.

#if CONFIG_EPAPER
    if (epd.Init(lut_full_update) != 0)
    {
      goto exit;
    }
#endif

    paint.Clear(Color::White);
    
    if (!ConnectToWiFi())
    {
      goto exit;
    }
    ConnectToNoaa(client, /*out*/ hourCurrent, /*out*/ minuteCurrent);

    OpenWeatherMapForecastData forecasts[5];
    int forecastCount = GetWeatherForecasts(forecasts, sizeof forecasts / sizeof forecasts[0]);

    DrawCentered(paint, y, "Low Tides", Font16);
    y += Font16.Height + 6;

    while (client.connected())
    {  
  	  /* 
  		Returned text looks like:
  		Date Time, Prediction, Type
  		2018-12-25 00:54,-3.304,L
  		2018-12-25 08:06,16.223,H
  		2018-12-25 13:54,7.533,L
  		2018-12-25 18:35,13.596,H  
      */
      long year = client.parseInt();
      client.read(); // '-'
      long month = client.parseInt();
      client.read(); // '-'
      long day = client.parseInt();
      long hour = client.parseInt();
      long minute = client.parseInt();
      long level = client.parseInt();
      client.readBytesUntil(',', rgch, CCH);
      char chLowHigh = client.read();
      bool fLow = ('L' == chLowHigh);
      client.readBytesUntil('\n', rgch, CCH);
      
      if (fToday && fLow && hour > 8 && hour < 19)
      {
        hourBest = hour;
        if (minute > 30)
          hourBest++;
      }

      if (fLow)
      {
        if (day != dayPrevious)
        {
          if (dayPrevious != 0)
          {
            fToday = false;
            // Draw line
            paint.DrawHorizontalLine(0, y - 3, paint.GetWidth(), Color::Black);
            y += 7;
          }
          dayPrevious = day;
        }
        
        // Draw time
        snprintf(rgch, CCH, "%i:%02i %cM", (0 == hour % 12) ? 12 : hour % 12, minute, hour < 12 ? 'A' : 'P');
        DrawCentered(paint, y, rgch, fontBig);
        y += fontBig.Height;

        // Draw level
        snprintf(rgch, CCH, "%i ft.", level);
        DrawCentered(paint, y, rgch, fontSmall);
        y += fontSmall.Height + 8;
      }
    }

    paint.DrawHorizontalLine(0, y - 3, paint.GetWidth(), Color::Black);
    y += 7;

    // Draw forecasts

    int hourPrev = -1; // Keep track of the previous hour seen
    int iBest = 0;
    int distanceBest = 24;
    int hourBestForecast = 0, monthBestForecast = 0, dayBestForecast = 0;

    // Find forceast closest to today's low tide
    
    for (int i = 0; i < forecastCount; i++)
    {
      time_t time = forecasts[i].observationTime;
      // convert to local time
      time += CONFIG_OFFSET_FROM_UTC * 3600;
      struct tm *timeInfo = gmtime(&time);
      int hour = timeInfo->tm_hour;

      if (hour < hourPrev)
      {
        // new day
        break;
      }

      // Keep track of forecast closest to low tide
      int distance = abs(hour - hourBest);
      if (distance < distanceBest)
      {
        iBest = i;
        hourBestForecast  = hour;
        monthBestForecast = timeInfo->tm_mon;
        dayBestForecast   = timeInfo->tm_mday;
        distanceBest      = distance;
      }  
      hourPrev = hour;
    }
      
    // Draw day and time
    snprintf(rgch, CCH, "%s %i, %i %cm",
             monthNames[monthBestForecast],
             dayBestForecast,
             (0 == hourBestForecast % 12) ? 12 : hourBestForecast % 12,
             hourBestForecast < 12 ? 'a' : 'p');
    DrawCentered(paint, y, rgch, fontSmall);
    y += fontSmall.Height + 2;

    // Draw temp and weather
    snprintf(rgch, CCH, "%i  %s",
             (int)(forecasts[iBest].temp + 0.5),
             forecasts[iBest].description.c_str());
    paint.DrawStringAt(X_MARGIN, y, rgch, &fontSmall, Color::Black);
    // Hack to draw a degree symbol using a period
    paint.DrawStringAt(X_MARGIN + fontSmall.Width * (strchr(rgch, ' ') - rgch), y - fontSmall.Height / 2, ".", &fontSmall, Color::Black);

    y += fontSmall.Height + 4;


    // Ordinarily hourCurrent == CONFIG_HOUR_TO_FETCH_DATA, but if we get a little off schedule
    // this will put us back on schedule.
    int hoursToSleep = 24 + CONFIG_HOUR_TO_FETCH_DATA - hourCurrent;
    restartsRemaining = hoursToSleep * 60 / CONFIG_MINUTES_PER_RESTART;
    restartcounter.Set(restartsRemaining);

#if 0
    snprintf(rgch, CCH, "%i %i:%02i", restartsRemaining, hourCurrent, minuteCurrent);
    sFONT &fontDbg = Font12;
    paint.DrawFilledRectangle(0, 250 - fontDbg.Height, strlen(rgch) * fontDbg.Width + 20, paint.GetHeight(), Color::White);
    paint.DrawStringAt(X_MARGIN, 250 - fontDbg.Height, rgch, &fontDbg, Color::Black);
#endif

#if CONFIG_EPAPER
    epd.SetFrameMemory(paint.GetImage(), 0, 0, paint.GetWidth(), paint.GetHeight());
    epd.DisplayFrame();
#endif
  }

exit:

#if CONFIG_USE_TPL5110
  // Tell the TPL5110 we are done.
  pinMode(CONFIG_DONE_PIN, OUTPUT);
  digitalWrite(CONFIG_DONE_PIN, HIGH);
  // No more code should execute.
#else
  esp_sleep_enable_timer_wakeup(86400000000ull/*1 day*/);
  esp_deep_sleep_start();
#endif
}

void loop()
{
}
