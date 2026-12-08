
#include "sensor_avg.h"

static float temp_buf[AVG_N];
static float hum_buf[AVG_N];
static int buf_idx = 0;
static int buf_count = 0;

static float temperatureAverage = 0.0f;
static float humidityAverage = 0.0f;
static const char *humidityLevel = nullptr;

static constexpr float H_DRY = 30.0f;
static constexpr float H_HUMID = 60.0f;
static constexpr float H_DANGER = 70.0f;
static constexpr float H_HYSTERESIS = 1.0f;

// Once crossed, each threshold has a lower exit point.
enum class HumidityBand { Dry, Ok, Humid, Danger };
static HumidityBand humidityBand = HumidityBand::Dry;

SemaphoreHandle_t xSensorMutex = NULL;

// Called once per new average while holding the sensor mutex.
static const char *humLevel(float h)
{
    const float dangerThreshold =
        humidityBand >= HumidityBand::Danger ? H_DANGER - H_HYSTERESIS : H_DANGER;
    const float humidThreshold =
        humidityBand >= HumidityBand::Humid ? H_HUMID - H_HYSTERESIS : H_HUMID;
    const float okThreshold =
        humidityBand >= HumidityBand::Ok ? H_DRY - H_HYSTERESIS : H_DRY;

    if (h >= dangerThreshold)
    {
        humidityBand = HumidityBand::Danger;
        return "danger";
    }
    if (h >= humidThreshold)
    {
        humidityBand = HumidityBand::Humid;
        return "humid";
    }
    if (h >= okThreshold)
    {
        humidityBand = HumidityBand::Ok;
        return "ok";
    }

    humidityBand = HumidityBand::Dry;
    return "dry";
}

void addSample(float t, float h)
{
    if (xSemaphoreTake(xSensorMutex, portMAX_DELAY) != pdTRUE)
    {
        return;
    }

    temp_buf[buf_idx] = t;
    hum_buf[buf_idx] = h;
    buf_idx = (buf_idx + 1) % AVG_N;
    if (buf_count < AVG_N)
    {
        buf_count++;
    }

    float temp_sum = 0.0f;
    float hum_sum = 0.0f;
    for (int i = 0; i < buf_count; i++)
    {
        temp_sum += temp_buf[i];
        hum_sum += hum_buf[i];
    }

    temperatureAverage = temp_sum / buf_count;
    const float newHumidityAverage = hum_sum / buf_count;
    humidityAverage = newHumidityAverage;
    const HumidityBand previousBand = humidityBand;
    const char *previousLevel = humidityLevel;
    const char *newLevel = humLevel(newHumidityAverage);
    humidityLevel = newLevel;
    const bool levelChanged = previousLevel != nullptr && humidityBand != previousBand;
    xSemaphoreGive(xSensorMutex);

    if (levelChanged)
    {
        Serial.printf("[HUM] level %s -> %s (%.1f %%)\n",
                      previousLevel, newLevel, newHumidityAverage);
    }
}

bool getAverage(float *t_avg, float *h_avg, const char **hum_level)
{
    if (xSemaphoreTake(xSensorMutex, portMAX_DELAY) != pdTRUE)
    {
        return false;
    }

    if (buf_count == 0)
    {
        xSemaphoreGive(xSensorMutex);
        return false;
    }

    *t_avg = temperatureAverage;
    *h_avg = humidityAverage;
    if (hum_level != nullptr)
    {
        *hum_level = humidityLevel;
    }
    xSemaphoreGive(xSensorMutex);
    return true;
}
