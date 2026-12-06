import next from "eslint-config-next";

const config = [...next, { ignores: [".next/**", "server.js"] }];
export default config;
