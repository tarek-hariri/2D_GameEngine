#include "AnimatedSprite.h"

#include "SDL_image.h"

#include <algorithm>

std::unique_ptr<AnimatedSprite> AnimatedSprite::Load(SDL_Renderer* renderer, const std::string& path) {
	IMG_Animation* animation = IMG_LoadAnimation(path.c_str());
	if (!animation) {
		// SDL_image only loads GIFs as animations: anything else is a still image, i.e. one frame.
		SDL_Surface* image = IMG_Load(path.c_str());
		if (!image) return nullptr;
		std::unique_ptr<AnimatedSprite> still(new AnimatedSprite);
		still->w = image->w;
		still->h = image->h;
		SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, image);
		SDL_FreeSurface(image);
		if (!texture) return nullptr;
		SDL_SetTextureScaleMode(texture, SDL_ScaleModeNearest);
		still->frames.push_back(texture);
		still->ends.push_back(1);
		return still;
	}

	std::unique_ptr<AnimatedSprite> sprite(new AnimatedSprite);
	sprite->w = animation->w;
	sprite->h = animation->h;
	Uint32 time = 0;
	for (int i = 0; i < animation->count; i++) {
		SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, animation->frames[i]);
		if (!texture) continue;
		SDL_SetTextureScaleMode(texture, SDL_ScaleModeNearest); // crisp pixels when scaled up
		// Browsers play GIF delays of 10 ms or less at 100 ms, and Showdown's sprites are made for browsers.
		const int delay = animation->delays ? animation->delays[i] : 0;
		time += delay > 10 ? delay : 100;
		sprite->frames.push_back(texture);
		sprite->ends.push_back(time);
	}
	IMG_FreeAnimation(animation);
	if (sprite->frames.empty()) return nullptr;
	return sprite;
}

AnimatedSprite::~AnimatedSprite() {
	for (SDL_Texture* frame : frames) SDL_DestroyTexture(frame);
}

void AnimatedSprite::Draw(SDL_Renderer* renderer, int centerX, int centerY, int scale) const {
	const Uint32 t = SDL_GetTicks() % ends.back();
	const size_t frame = std::upper_bound(ends.begin(), ends.end(), t) - ends.begin();
	const SDL_Rect dest{ centerX - w * scale / 2, centerY - h * scale / 2, w * scale, h * scale };
	SDL_RenderCopy(renderer, frames[std::min(frame, frames.size() - 1)], nullptr, &dest);
}
