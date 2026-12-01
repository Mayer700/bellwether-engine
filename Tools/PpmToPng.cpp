#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include <iostream>
#include <fstream>
#include <vector>
#include <string>

int main(int argc, char** argv)
{
	if (argc < 3)
	{
		std::cerr << "Usage: ppm2png <input.ppm> <output.png>\n";
		return 1;
	}
	std::ifstream in(argv[1], std::ios::binary);
	if (!in)
	{
		std::cerr << "Cannot open " << argv[1] << '\n';
		return 1;
	}
	std::string magic;
	int w = 0, h = 0, maxVal = 0;
	in >> magic >> w >> h >> maxVal;
	in.get(); // skip single whitespace character after header
	std::vector<unsigned char> rgb(w * h * 3);
	in.read(reinterpret_cast<char*>(rgb.data()), rgb.size());
	if (!stbi_write_png(argv[2], w, h, 3, rgb.data(), w * 3))
	{
		std::cerr << "Failed to write " << argv[2] << '\n';
		return 1;
	}
	std::cout << "Saved " << argv[2] << " (" << w << "x" << h << ")\n";
	return 0;
}

