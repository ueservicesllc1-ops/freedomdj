FROM nginx:alpine

# Copy static Freedom Studios website from /docs
COPY docs/ /usr/share/nginx/html/

# Bind Nginx dynamically to Railway's $PORT (defaults to 8080)
RUN mkdir -p /etc/nginx/templates && printf 'server {\n\
    listen ${PORT};\n\
    listen [::]:${PORT};\n\
    server_name _;\n\
    root /usr/share/nginx/html;\n\
    index index.html;\n\
    gzip on;\n\
    gzip_types text/plain text/css application/javascript application/json image/svg+xml;\n\
    location / {\n\
        try_files $uri $uri/ /index.html;\n\
    }\n\
}\n' > /etc/nginx/templates/default.conf.template

ENV PORT=8080
EXPOSE 8080
