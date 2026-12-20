# The Super3DX+ server: docker build -t s3dx . ; docker run -d -p 8790:8790 -v s3dx-data:/srv/s3dx s3dx
FROM python:3.12-slim
WORKDIR /app
COPY s3dx_server.py schema.sql namedb.json ./
COPY admin ./admin
RUN useradd --system --home /srv/s3dx s3dx && mkdir -p /srv/s3dx && chown s3dx /srv/s3dx
USER s3dx
VOLUME /srv/s3dx
EXPOSE 8790
CMD ["python", "/app/s3dx_server.py", "--config", "/srv/s3dx/config.json"]
