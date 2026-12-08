
#ifndef SENSOR_AVG_H
#define SENSOR_AVG_H

#include <Arduino.h>

#define AVG_N 10

extern SemaphoreHandle_t xSensorMutex;

void addSample(float t, float h);
bool getAverage(float *t_avg, float *h_avg, const char **hum_level = nullptr);

#endif
