#pragma once

#include "SDL.h"

#include <memory>
#include <string>
#include <vector>

// An animated GIF (e.g. Showdown's gen5ani Pokemon sprites), looping with each frame's own delay. Other image
// files load as a single still frame.
class AnimatedSprite {
public:
	// nullptr if the file is missing or isn't an image.
	static std::unique_ptr<AnimatedSprite> Load(SDL_Renderer* renderer, const std::string& path);
	~AnimatedSprite();
	AnimatedSprite(const AnimatedSprite&) = delete;
	AnimatedSprite& operator=(const AnimatedSprite&) = delete;

	int Width() const { return w; }
	int Height() const { return h; }

	// Draws the current frame (by wall-clock time) scaled by `scale` with nearest-neighbour pixels, its centre
	// at (centerX, centerY).
	void Draw(SDL_Renderer* renderer, int centerX, int centerY, int scale) const;

private:
	AnimatedSprite() = default;

	int w = 0, h = 0;
	std::vector<SDL_Texture*> frames;
	std::vector<Uint32> ends; // when each frame ends, in ms from the start of the loop
};
