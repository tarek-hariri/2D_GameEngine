#pragma once

#include "SDL.h"
#include "SDL_ttf.h"

#include <string>
#include <unordered_map>
#include <vector>

// Draws text in one font at one size. Each (text, colour) pair is rendered to a texture once and reused,
// so drawing the same labels every frame is cheap. Needs TTF_Init() to have been called.
class TextRenderer {
public:
	TextRenderer(SDL_Renderer* renderer, const std::string& fontPath, int pointSize);
	~TextRenderer();
	TextRenderer(const TextRenderer&) = delete;
	TextRenderer& operator=(const TextRenderer&) = delete;

	bool Loaded() const { return font != nullptr; }

	// Draws text with its top-left corner at (x, y), with a GBA-style drop shadow if shadow.a > 0.
	// Returns the text's width.
	int Draw(const std::string& text, int x, int y, SDL_Color color, SDL_Color shadow = { 0, 0, 0, 0 });
	int Width(const std::string& text);
	int LineHeight() const { return lineHeight; }

	// Splits text into lines no wider than maxWidth (breaking at spaces and '\n').
	std::vector<std::string> Wrap(const std::string& text, int maxWidth);

	bool HasGlyph(Uint32 codepoint) const;

private:
	struct Entry { SDL_Texture* texture; int w, h; };
	const Entry* Get(const std::string& text, SDL_Color color);
	void ClearCache();

	SDL_Renderer* renderer;
	TTF_Font* font = nullptr;
	int lineHeight = 0;
	int shadowOffset = 1;
	std::unordered_map<std::string, Entry> cache;
};
