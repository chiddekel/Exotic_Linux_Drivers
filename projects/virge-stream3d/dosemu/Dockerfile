FROM localhost/virge-dosbox-build
RUN apt-get update && apt-get install -y bzip2 autoconf bin86 bison bsdmainutils flex libx11-dev libxext-dev libxxf86vm-dev \
	libice-dev libslang2-dev xfonts-utils libxt-dev autotools-dev libgpm-dev libasound2-dev libsndfile1-dev libsdl1.2-dev \
 && apt-get clean && rm -rf /var/lib/apt/lists/*
