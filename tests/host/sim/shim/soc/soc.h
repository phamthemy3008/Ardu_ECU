#pragma once
#include <cstdint>
// register writes go to the simulated GPIO/RTC model (harness.cpp)
void simRegWrite(uint32_t addr, uint32_t val);
#define REG_WRITE(a, v) simRegWrite((uint32_t)(a), (uint32_t)(v))
#define WRITE_PERI_REG(a, v) simRegWrite((uint32_t)(a), (uint32_t)(v))
uint32_t simRegRead(uint32_t addr);
#define REG_READ(a) simRegRead((uint32_t)(a))
