
#include "global.h"
#include "mainserver.h"
#include "sensor_avg.h"

void internet_task(void *pvParameters)
{
    while (1)
    {
        if (xSemaphoreTake(xBinarySemaphoreInternet,
                           portMAX_DELAY) == pdTRUE)
        {
            Serial.println("[NET] Internet ready");

        }
    }
}

void sensor_task(void *pvParameters)
{
    while (1)
    {
        // Tao gia tri cam bien tho
        glob_temperature = 28.0 + random(0, 300) / 100.0;
        glob_humidity = 60.0 + random(0, 500) / 100.0;

        // Bai 1: Them mau vao bo dem vong
        addSample(glob_temperature, glob_humidity);

        float t_avg;
        float h_avg;

        // Tinh va in gia tri trung binh
        if (getAverage(&t_avg, &h_avg))
        {
            Serial.printf(
                "[SENSOR] Raw: T=%.2f C, H=%.2f %% | "
                "AVG: T=%.2f C, H=%.2f %%\n",
                glob_temperature,
                glob_humidity,
                t_avg,
                h_avg
            );
        }

        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

void setup()
{
    Serial.begin(115200);

    // Khoi tao binary semaphore cua bai 0
    xBinarySemaphoreInternet = xSemaphoreCreateBinary();

    // Bai 1: Khoi tao mutex
    xSensorMutex = xSemaphoreCreateMutex();

    // Kiem tra khoi tao thanh cong
    if (xBinarySemaphoreInternet == NULL ||
        xSensorMutex == NULL)
    {
        Serial.println("[ERROR] Semaphore/Mutex creation failed");
        return;
    }

    // Khoi tao cac task
    xTaskCreate(main_server_task, "server",
                8192, NULL, 2, NULL);

    xTaskCreate(internet_task, "internet",
                4096, NULL, 1, NULL);

    // Formatting floating-point sensor readings uses additional stack.
    xTaskCreate(sensor_task, "sensor",
                4096, NULL, 1, NULL);
}

void loop()
{
    vTaskDelay(pdMS_TO_TICKS(1000));
}
