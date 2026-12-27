#ifndef ARCANUM_FLIP_BATTERY_H_
#define ARCANUM_FLIP_BATTERY_H_

// Says when the battery runs low, at the top left. Otherwise there's nothing.

void flip_battery_tick(float seconds);
void flip_battery_draw(void);

// In percent, or -1 if there's nothing to say.
int flip_battery_low(void);

#endif /* ARCANUM_FLIP_BATTERY_H_ */
