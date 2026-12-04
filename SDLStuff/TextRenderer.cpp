#include "TextRenderer.h"

#include <iostream>

TextRenderer::TextRenderer(SDL_Renderer* renderer, const std::string& fontPath, int pointSize) : renderer(renderer) {
	font = TTF_OpenFont(fontPath.c_str(), pointSize);
	if (!font) {
		std::cout << "Couldn't load font " << fontPath << ": " << TTF_GetError() << "\n";
		return;
	}
	TTF_SetFontHinting(font, TTF_HINTING_MONO); // it's a pixel font: keep edges sharp
	lineHeight = TTF_FontLineSkip(font);
	shadowOffset = pointSize >= 24 ? 2 : 1;
}

TextRenderer::~TextRenderer() {
	ClearCache();
	if (font) TTF_CloseFont(font);
}

void TextRenderer::ClearCache() {
	for (auto& [key, entry] : cache) SDL_DestroyTexture(entry.texture);
	cache.clear();
}

const TextRenderer::Entry* TextRenderer::Get(const std::string& text, SDL_Color color) {
	if (!font || text.empty()) return nullptr;
	std::string key(4, '\0');
	key[0] = char(color.r); key[1] = char(color.g); key[2] = char(color.b); key[3] = char(color.a);
	key += text;
	if (auto it = cache.find(key); it != cache.end()) return &it->second;

	if (cache.size() > 2048) ClearCache(); // battle logs keep producing new strings; don't grow forever

	// Solid (not Blended): no antialiasing, which is what a pixel font wants.
	SDL_Surface* surface = TTF_RenderUTF8_Solid(font, text.c_str(), color);
	if (!surface) return nullptr;
	SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
	Entry entry{ texture, surface->w, surface->h };
	SDL_FreeSurface(surface);
	if (!texture) return nullptr;
	SDL_SetTextureAlphaMod(texture, color.a);
	return &cache.emplace(std::move(key), entry).first->second;
}

int TextRenderer::Draw(const std::string& text, int x, int y, SDL_Color color, SDL_Color shadow) {
	if (shadow.a > 0) {
		if (const Entry* s = Get(text, shadow)) {
			SDL_Rect dst{ x + shadowOffset, y + shadowOffset, s->w, s->h };
			SDL_RenderCopy(renderer, s->texture, nullptr, &dst);
		}
	}
	const Entry* e = Get(text, color);
	if (!e) return 0;
	SDL_Rect dst{ x, y, e->w, e->h };
	SDL_RenderCopy(renderer, e->texture, nullptr, &dst);
	return e->w;
}

int TextRenderer::Width(const std::string& text) {
	int w = 0, h = 0;
	if (font && !text.empty()) TTF_SizeUTF8(font, text.c_str(), &w, &h);
	return w;
}

std::vector<std::string> TextRenderer::Wrap(const std::string& text, int maxWidth) {
	std::vector<std::string> lines;
	size_t paragraphStart = 0;
	while (paragraphStart <= text.size()) {
		size_t paragraphEnd = text.find('\n', paragraphStart);
		if (paragraphEnd == std::string::npos) paragraphEnd = text.size();
		const std::string paragraph = text.substr(paragraphStart, paragraphEnd - paragraphStart);

		std::string line;
		size_t wordStart = 0;
		while (wordStart <= paragraph.size()) {
			size_t wordEnd = paragraph.find(' ', wordStart);
			if (wordEnd == std::string::npos) wordEnd = paragraph.size();
			const std::string word = paragraph.substr(wordStart, wordEnd - wordStart);
			const std::string candidate = line.empty() ? word : line + " " + word;
			if (!line.empty() && Width(candidate) > maxWidth) {
				lines.push_back(line);
				line = word;
			}
			else {
				line = candidate;
			}
			wordStart = wordEnd + 1;
		}
		lines.push_back(line);
		paragraphStart = paragraphEnd + 1;
	}
	return lines;
}

bool TextRenderer::HasGlyph(Uint32 codepoint) const {
	return font && TTF_GlyphIsProvided32(font, codepoint);
}
