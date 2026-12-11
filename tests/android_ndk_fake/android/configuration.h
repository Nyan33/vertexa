#pragma once
typedef struct { int dp; } AConfiguration;
static inline AConfiguration *AConfiguration_new(void) { static AConfiguration c; return &c; }
static inline void AConfiguration_fromAssetManager(AConfiguration *c,void *assets) { (void)assets; c->dp=240; }
static inline int AConfiguration_getDensity(const AConfiguration *c) { return c->dp; }
static inline void AConfiguration_delete(AConfiguration *c) { (void)c; }
